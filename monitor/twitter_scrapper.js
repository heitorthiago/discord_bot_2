'use strict';
// Uso: node twitter_scrapper.js <usuario>
// stdout: somente UMA linha JSON. stderr: logs.
const fs = require('fs');
const puppeteer = require('puppeteer-core');

const MODULE = 'twitter_scrapper.js';
// O link /status/<id> é bem mais estável que os atributos data-testid
const TWEET = 'article a[href*="/status/"]';
const LOGIN = 'input[autocomplete="username"]';

const DEBUG = process.env.TWITTER_DEBUG !== '0';
const log = (msg) => process.stderr.write(`[LOG] [${MODULE}] ${String(msg).replace(/\s+/g, ' ')}\n`);
const debug = (msg) => { if (DEBUG) log(`[DEBUG] ${msg}`); };
const debugDir = () => process.env.DEBUG_DIR || '/app/data/debug';
const clean = (url) => url.split('?')[0].slice(0, 150); // sem query string
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function applySession(page) {
    const { X_AUTH_TOKEN, X_CT0 } = process.env;
    if (!X_AUTH_TOKEN || !X_CT0) {
        log('X_AUTH_TOKEN/X_CT0 ausentes: tentando sem login (o X pode bloquear ou mostrar posts antigos).');
        return;
    }
    const base = { domain: '.x.com', path: '/', secure: true };
    await page.setCookie(
        { ...base, name: 'auth_token', value: X_AUTH_TOKEN.trim(), httpOnly: true },
        { ...base, name: 'ct0', value: X_CT0.trim() }
    );
}

function attachDebug(page, pending) {
    page.on('console', (m) => {
        if (['error', 'warn', 'warning'].includes(m.type())) debug(`console.${m.type()}: ${m.text().slice(0, 300)}`);
    });
    page.on('pageerror', (e) => debug(`Erro de JS na página: ${e.message}`));
    page.on('requestfailed', (r) => debug(`Requisição falhou: ${r.failure()?.errorText} ${clean(r.url())}`));
    page.on('response', (response) => pending.push(inspect(response).catch((e) => debug(`Falha ao ler resposta: ${e.message}`))));
}

// Mostra o que a API interna do X respondeu; é aqui que o bloqueio costuma aparecer
async function inspect(response) {
    const url = response.url();
    const status = response.status();
    const api = /\/graphql\/|api\.(x|twitter)\.com\//.test(url);
    if (!api && status < 400) return;

    const headers = response.headers();
    const limit = headers['x-rate-limit-remaining'];
    debug(`HTTP ${status} ${clean(url)}${limit === undefined ? '' : ` (limite restante: ${limit})`}`);

    if (!api || response.request().method() === 'OPTIONS') return;
    const body = await response.text();
    if (status >= 400) return debug(`  corpo: ${body.slice(0, 400)}`);

    if (/UserByScreenName|UserTweets/.test(url)) {
        const json = JSON.parse(body);
        if (json.errors) debug(`  erros da API: ${JSON.stringify(json.errors.map((e) => e.message)).slice(0, 400)}`);
        const ids = new Set(body.match(/"tweet-\d+"/g) || []);
        debug(`  ${body.length} bytes; tweets na resposta: ${ids.size}; data: ${JSON.stringify(json.data).slice(0, 300)}`);
    }
}

async function dumpPage(browser, page, user) {
    const info = await page.evaluate(() => ({
        title: document.title,
        articles: document.querySelectorAll('article').length,
        testids: [...new Set([...document.querySelectorAll('[data-testid]')].map((e) => e.dataset.testid))],
        text: document.body?.innerText || ''
    }));
    debug(`URL final: ${clean(page.url())}`);
    debug(`Título: ${info.title} | elementos <article>: ${info.articles}`);
    debug(`data-testid presentes: ${info.testids.slice(0, 60).join(', ')}`);
    debug(`Texto visível: ${info.text.replace(/\s+/g, ' ').slice(0, 1500)}`);
    const names = (await browser.cookies()).map((c) => c.name);
    debug(`Cookies após carregar (só nomes): ${names.join(', ')}`);
    fs.mkdirSync(debugDir(), { recursive: true });
    fs.writeFileSync(`${debugDir()}/${user}.html`, await page.content());
    debug(`HTML salvo em ${debugDir()}/${user}.html`);
}

// Procura o objeto do post (rest_id) no JSON e devolve o texto dele
function findText(node, id) {
    if (!node || typeof node !== 'object') return '';
    if (node.rest_id === id) {
        const note = node.note_tweet?.note_tweet_results?.result?.text; // posts longos
        const text = note || node.legacy?.full_text || node.details?.full_text;
        if (text) return text;
    }
    for (const child of Object.values(node)) {
        const found = findText(child, id);
        if (found) return found;
    }
    return '';
}

function captureTimeline(page, user, timelines) {
    page.on('response', (response) => {
        if (!/\/(UserOriginalsTimeline|UserTweets)\b/.test(response.url())) return;
        if (response.request().method() === 'OPTIONS') return;
        timelines.push(response.json().then((body) => {
            if (DEBUG) {
                fs.mkdirSync(debugDir(), { recursive: true });
                fs.writeFileSync(`${debugDir()}/${user}-timeline.json`, JSON.stringify(body));
            }
            return body;
        }).catch((e) => debug(`Falha ao ler a timeline: ${e.message}`)));
    });
}

async function saveScreenshot(page, user) {
    if (!DEBUG && process.env.SAVE_DEBUG_SCREENSHOT !== '1') return;
    const dir = debugDir();
    try {
        fs.mkdirSync(dir, { recursive: true });
        const file = `${dir}/${user}.png`;
        await page.screenshot({ path: file });
        log(`Screenshot salvo em ${file}`);
    } catch (error) {
        log(`Falha ao salvar screenshot: ${error.message}`);
    }
}

async function scrape(browser, user) {
    const page = await browser.newPage();
    const pending = [];
    if (DEBUG) attachDebug(page, pending);
    const timelines = [];
    captureTimeline(page, user, timelines);
    try {
        debug(`Node ${process.version} | navegador ${await browser.version()}`);
        debug(`X_AUTH_TOKEN: ${(process.env.X_AUTH_TOKEN || '').trim().length} caracteres | X_CT0: ${(process.env.X_CT0 || '').trim().length} caracteres`);
        await applySession(page);
        const userAgent = (await browser.userAgent()).replace('HeadlessChrome', 'Chrome');
        await page.setUserAgent(userAgent);
        await page.setViewport({ width: 1366, height: 1600 });

        debug(`User-Agent: ${userAgent}`);
        debug(`Abrindo https://x.com/${user}`);
        const response = await page.goto(`https://x.com/${user}`, { waitUntil: 'domcontentloaded', timeout: 30000 });
        debug(`Página respondeu HTTP ${response?.status()} em ${clean(page.url())}`);
        await page.waitForSelector(`${TWEET}, ${LOGIN}`, { timeout: 25000 }).catch((e) => debug(`Espera por tweet/login falhou: ${e.message}`));
        debug(`Artigos de tweet: ${(await page.$$(TWEET)).length}`);

        if (/\/(login|i\/flow)/.test(page.url()) || await page.$(LOGIN)) {
            throw new Error('O X exigiu login: confira X_AUTH_TOKEN e X_CT0 no .env (podem ter expirado).');
        }
        if (!await page.$(TWEET)) {
            throw new Error('Nenhum tweet carregou (perfil vazio/protegido, bloqueio ou mudança no site).');
        }
        await sleep(2000); // deixa o restante da timeline renderizar

        // Ignora reposts (link de outro autor). O maior ID é o mais recente,
        // então um tweet fixado antigo não atrapalha.
        const latest = await page.$$eval(TWEET, (anchors, username) => {
            let best = null;
            for (const anchor of anchors) {
                const match = anchor.getAttribute('href').match(/^(?:https:\/\/x\.com)?\/([^/]+)\/status\/(\d+)/);
                if (!match || match[1].toLowerCase() !== username.toLowerCase()) continue;
                if (best && BigInt(match[2]) <= BigInt(best.id)) continue;
                const textEl = anchor.closest('article').querySelector('[data-testid="tweetText"], div[lang]');
                best = {
                    id: match[2],
                    link: `https://x.com/${match[1]}/status/${match[2]}`,
                    text: textEl?.innerText.trim() || ''
                };
            }
            return best;
        }, user);

        if (!latest) throw new Error('Nenhuma postagem própria encontrada (apenas reposts?).');

        // O texto vem de preferência da resposta da API, que não depende do HTML
        for (const body of await Promise.all(timelines)) {
            const text = findText(body, latest.id);
            if (text) latest.text = text;
        }
        debug(`Post ${latest.id}, texto com ${latest.text.length} caracteres`);
        return latest;
    } catch (error) {
        log(`Erro: ${error.stack || error.message}`);
        if (DEBUG) {
            await Promise.race([Promise.allSettled(pending), sleep(5000)]);
            await dumpPage(browser, page, user).catch((e) => debug(`Falha no diagnóstico: ${e.message}`));
        }
        await saveScreenshot(page, user);
        throw error;
    }
}

async function main() {
    const user = (process.argv[2] || '').replace(/^@/, '').trim();
    if (!/^\w{1,15}$/.test(user)) throw new Error(`Usuário inválido: "${user}"`);

    const browser = await puppeteer.launch({
        headless: true,
        executablePath: process.env.PUPPETEER_EXECUTABLE_PATH || '/usr/bin/chromium',
        args: [
            '--no-sandbox',
            '--disable-dev-shm-usage',
            '--disable-gpu',
            '--disable-blink-features=AutomationControlled',
            '--lang=pt-BR'
        ]
    });

    try {
        return await scrape(browser, user);
    } finally {
        await browser.close().catch(() => {});
    }
}

main()
    .then((result) => process.stdout.write(`${JSON.stringify(result)}\n`))
    .catch((error) => {
        process.stdout.write(`${JSON.stringify({ error: error.message })}\n`);
        process.exitCode = 1;
    });
