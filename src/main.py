import os
import discord
import asyncio
from discord.ext import commands

from utils.logger import log, set_global_logs
from math_tools.math_wrapper import evaluate_math_expression, set_c_logs
from welcome.welcome_message import welcome_message
from monitor.monitor_wrapper import TwitterMonitor

MASTER_LOGS = True

set_global_logs(MASTER_LOGS)
set_c_logs(MASTER_LOGS)

intents = discord.Intents.default()
intents.message_content = True
intents.members = True

bot = commands.Bot(command_prefix='!', intents=intents)

async def setup_hook():
    # Roda uma única vez (on_ready pode repetir a cada reconexão)
    target_user = os.getenv('TWITTER_TARGET_USER')
    channel_id = os.getenv('TWITTER_CHANNEL_ID')

    if not target_user or not channel_id:
        log("main.py", "TWITTER_TARGET_USER ou TWITTER_CHANNEL_ID não configurado. Monitoramento inativo.")
        return

    bot.twitter_monitor = TwitterMonitor(bot, target_user, channel_id, interval=300)
    bot.twitter_task = asyncio.create_task(bot.twitter_monitor.start_loop())

bot.setup_hook = setup_hook

@bot.event
async def on_ready():
    log("main.py", f"Bot iniciado. Logado como {bot.user.name}")
    print(f'Logged in as {bot.user.name} - htishida_bot')

@bot.event
async def on_member_join(member: discord.Member):
    log("main.py", f"Novo membro entrou: {member.name}")
    channel_id = os.getenv('WELCOME_CHANNEL_ID')

    if not channel_id:
        log("main.py", "WELCOME_CHANNEL_ID não configurado no .env")
        return

    channel = bot.get_channel(int(channel_id))
    if not channel:
        try:
            channel = await bot.fetch_channel(int(channel_id))
        except Exception as e:
            log("main.py", f"Erro ao buscar canal de boas-vindas: {e}")
            return

    text, image_path = await welcome_message(member)

    if image_path and os.path.exists(image_path):
        await channel.send(content=text, file=discord.File(image_path))
        os.remove(image_path)
    else:
        await channel.send(content=text)

@bot.command()
async def twitter(ctx):
    """Comando para checar manualmente a página do Twitter agora"""
    log("main.py", f"Comando !twitter chamado por {ctx.author.name}")

    if not hasattr(bot, 'twitter_monitor'):
        await ctx.send("O monitoramento do Twitter não está configurado.")
        return

    # Envia aviso de processamento
    msg = await ctx.send(f"Iniciando verificação manual de @{bot.twitter_monitor.target_username}...")

    # Executa a checagem com a flag manual=True
    resultado = await bot.twitter_monitor.check_once(manual=True)

    # Atualiza a mensagem com o resultado retornado pela função
    await msg.edit(content=f"**Resultado:** {resultado}")

@bot.command()
async def math(ctx, *, expression):
    log("main.py", f"Comando !math chamado por {ctx.author.name}")
    try:
        result = evaluate_math_expression(expression)
        await ctx.send(f'Result: {result}')
    except Exception as e:
        log("main.py", f"Erro: {e}")
        await ctx.send(f'Error: {e}')

@bot.command()
async def welcome(ctx, user: discord.Member = None):
    user = user or ctx.author
    log("main.py", f"Comando !welcome chamado para {user.name}")
    text, image_path = await welcome_message(user)

    if image_path and os.path.exists(image_path):
        await ctx.send(content=text, file=discord.File(image_path))
        os.remove(image_path)
    else:
        await ctx.send(content=text)

if __name__ == "__main__":
    log("main.py", "Iniciando o bot do Discord...")
    bot.run(os.getenv('DISCORD_TOKEN'))