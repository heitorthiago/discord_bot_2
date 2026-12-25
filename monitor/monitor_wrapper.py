import asyncio
import json
import os

import discord

from utils.logger import log

MODULE = "monitor_wrapper.py"
BASE_DIR = os.path.dirname(os.path.abspath(__file__))
SCRIPT_PATH = os.path.join(BASE_DIR, "twitter_scrapper.js")
STATE_PATH = os.getenv("TWITTER_STATE_PATH", "/app/data/twitter_state.json")
SCRAPER_TIMEOUT = 120


class TwitterMonitor:
    def __init__(self, bot, target_username, channel_id, interval=300):
        self.bot = bot
        self.target_username = target_username.strip().lstrip("@")
        self.channel_id = int(channel_id)
        self.interval = interval
        self._lock = asyncio.Lock()  # impede checagem manual e automática juntas
        self.last_tweet_id = self._load_state()

    def _load_state(self):
        try:
            with open(STATE_PATH, encoding="utf-8") as f:
                return int(json.load(f).get(self.target_username.lower(), 0))
        except FileNotFoundError:
            return 0
        except (OSError, ValueError, TypeError, AttributeError) as e:
            log(MODULE, f"Estado ilegível, começando do zero: {e}")
            return 0

    def _save_state(self):
        try:
            os.makedirs(os.path.dirname(STATE_PATH), exist_ok=True)
            with open(STATE_PATH, "w", encoding="utf-8") as f:
                json.dump({self.target_username.lower(): self.last_tweet_id}, f)
        except OSError as e:
            log(MODULE, f"Não foi possível salvar o estado: {e}")

    async def fetch_latest_tweet(self):
        process = await asyncio.create_subprocess_exec(
            "node", SCRIPT_PATH, self.target_username,
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
        )

        async def forward_logs():
            # repassa cada linha assim que chega, mesmo que o scraper trave depois
            while line := await process.stderr.readline():
                text = line.decode("utf-8", errors="replace").rstrip()
                if text.startswith("[LOG]"):
                    print(text, flush=True)
                elif text:
                    log(MODULE, f"node: {text}")

        readers = asyncio.gather(process.stdout.read(), forward_logs())
        done, _ = await asyncio.wait({readers}, timeout=SCRAPER_TIMEOUT)

        if not done:
            log(MODULE, f"Scraper excedeu {SCRAPER_TIMEOUT}s, encerrando.")
            process.terminate()  # o Puppeteer fecha o Chromium ao receber SIGTERM
            done, _ = await asyncio.wait({readers}, timeout=10)
            if not done:
                process.kill()
            await readers
            await process.wait()
            return {"error": f"Scraper excedeu {SCRAPER_TIMEOUT} segundos."}

        stdout, _ = await readers
        await process.wait()
        log(MODULE, f"Node terminou com código {process.returncode}.")

        output = stdout.decode("utf-8", errors="replace").strip()
        try:
            data = json.loads(output)
        except json.JSONDecodeError:
            return {"error": f"Resposta inválida do Node (código {process.returncode}): {output[:200]!r}"}
        return data if isinstance(data, dict) else {"error": "Formato de resposta inesperado."}

    async def check_once(self, manual=False):
        async with self._lock:
            tag = "Manual" if manual else "Automático"
            log(MODULE, f"[{tag}] Verificando @{self.target_username}...")
            data = await self.fetch_latest_tweet()

            if "error" in data:
                log(MODULE, f"[{tag}] Falha: {data['error']}")
                return f"Não foi possível extrair a postagem: {data['error']}"

            tweet_id = int(data["id"])
            # "<=" também evita repostar um tweet antigo se o mais novo for apagado
            if tweet_id <= self.last_tweet_id:
                log(MODULE, f"[{tag}] Nenhuma postagem nova.")
                return "Nenhuma postagem nova desde a última checagem."

            channel = self.bot.get_channel(self.channel_id) or await self.bot.fetch_channel(self.channel_id)
            text = data.get("text", "")[:1500]
            await channel.send(
                f"**Nova postagem de @{self.target_username}!**\n{text}\n{data['link']}",
                allowed_mentions=discord.AllowedMentions.none(),  # tweet não pode marcar @everyone
            )

            # só registra depois de enviar com sucesso
            self.last_tweet_id = tweet_id
            self._save_state()
            log(MODULE, f"[{tag}] Enviada: {data['link']}")
            return f"Nova postagem enviada no canal!\n{data['link']}"

    async def start_loop(self):
        await self.bot.wait_until_ready()
        log(MODULE, f"Loop iniciado: @{self.target_username} a cada {self.interval} segundos.")

        while not self.bot.is_closed():
            try:
                await self.check_once()
            except Exception as e:  # um erro não pode matar o loop
                log(MODULE, f"Erro inesperado: {type(e).__name__}: {e}")
            await asyncio.sleep(self.interval)
