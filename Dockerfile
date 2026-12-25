FROM python:3.11-slim

WORKDIR /app

ENV PYTHONPATH=/app
ENV PYTHONUNBUFFERED=1
ENV PUPPETEER_EXECUTABLE_PATH=/usr/bin/chromium

# O pacote chromium já traz as bibliotecas de que o navegador precisa
RUN apt-get update && apt-get install -y \
    gcc make libc-dev libcairo2-dev libfreetype6-dev pkg-config \
    curl ca-certificates gnupg chromium fonts-noto-color-emoji \
    && curl -fsSL https://deb.nodesource.com/setup_22.x | bash - \
    && apt-get install -y nodejs \
    && rm -rf /var/lib/apt/lists/*

# Dependências Python
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

# Dependências Node
COPY monitor/package.json monitor/
RUN cd monitor && npm install --omit=dev

# Código fonte
COPY . .

RUN curl -fsSL -o welcome/stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
RUN gcc -shared -fPIC -o /usr/local/lib/libmath.so math_tools/math_engine.c -lm
RUN gcc -shared -fPIC -o /usr/local/lib/libwelcome.so welcome/welcome_engine.c $(pkg-config --cflags --libs cairo) -lm

CMD ["python", "src/main.py"]
