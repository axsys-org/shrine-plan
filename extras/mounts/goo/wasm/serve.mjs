// Serve the build directory. Input and component state live in the browser.
import {createReadStream, existsSync, watch} from 'node:fs';
import {realpath, stat} from 'node:fs/promises';
import {createServer} from 'node:http';
import {once} from 'node:events';
import {dirname, extname, resolve, sep} from 'node:path';

const [directory, portText = '8767',option,grantFile] = process.argv.slice(2);
if (!directory || !/^\d+$/.test(portText) || Number(portText) > 65535) {
    throw new Error('Usage: node serve.mjs BUILD_DIRECTORY [PORT] [--shaders]');
}
const root = await realpath(directory);
const types = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.mjs': 'text/javascript; charset=utf-8',
    '.json': 'application/json',
    '.wasm': 'application/wasm',
    '.ttf': 'font/ttf',
    '.webp': 'image/webp',
    '.css': 'text/css; charset=utf-8',
    '.wgsl': 'text/plain',
    '.glsl': 'text/plain',
};

let peer;
const server = createServer(async (request, response) => {
    if(peer && request.url.startsWith('/_live/')){
        try {await peer.handle(request,response);} catch {response.destroy();}
        return;
    }
    if (request.method !== 'GET' && request.method !== 'HEAD') {
        response.writeHead(405, {Allow: 'GET, HEAD'}).end();
        return;
    }
    try {
        const name = decodeURIComponent(new URL(request.url, 'http://localhost').pathname);
        if (option==='--shaders' && name==='/_shaders' && request.method==='GET') {
            response.writeHead(200, {'Content-Type':'text/event-stream','Cache-Control':'no-store'});
            response.write(': ready\n\n');
            const changed=(_,file)=>{
                if (file?.endsWith('.wgsl') && existsSync(resolve(root,file)))
                    response.write('data: '+JSON.stringify(file)+'\n\n');
            };
            const watcher=watch(root,changed);
            watcher.on('error',()=>response.destroy());
            response.on('close',()=>watcher.close());
            changed(null,'paints.frag.wgsl');
            return;
        }
        const file = await realpath(resolve(root, '.' + (name === '/' ? '/index.html' : name)));
        if (!file.startsWith(root + sep)) {
            response.writeHead(404).end();
            return;
        }
        const info = await stat(file);
        if (!info.isFile()) {
            response.writeHead(404).end();
            return;
        }
        response.writeHead(200, {
            'Content-Type': types[extname(file)] || 'application/octet-stream',
            'Content-Length': info.size,
            'Cache-Control': 'no-cache',
            'X-Content-Type-Options': 'nosniff',
        });
        if (request.method === 'HEAD') {
            response.end();
            return;
        }
        const stream = createReadStream(file);
        response.on('close', () => stream.destroy());
        stream.on('error', () => response.destroy());
        stream.pipe(response);
    } catch (error) {
        const missing = error.code === 'ENOENT' || error.code === 'ENOTDIR';
        response.writeHead(missing ? 404 : 400).end();
    }
});
server.listen(Number(portText), '127.0.0.1');
await once(server,'listening');
const port=server.address().port;
if(option==='--live') {
    const parent=await realpath(dirname(grantFile));
    if(parent===root||parent.startsWith(root+sep)) throw Error('Peer file must be outside the site');
    peer=await (await import('../../petafab-live/peer.mjs')).openPeer(grantFile,port);
}
console.log('Serving http://127.0.0.1:'+port+'/'+(peer?.fragment??''));
if(peer) console.log('Attach with EDEN_PEER_FILE='+JSON.stringify(grantFile)+' x/eden-foil --repl --mount petafab-live');
