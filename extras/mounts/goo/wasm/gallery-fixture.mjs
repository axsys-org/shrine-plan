// Shared by the Node gallery suites. A test still owns its own Wisp instance.
import {readFile} from 'node:fs/promises';
import {join} from 'node:path';

export async function galleryFixture(site=process.argv[2],pinPath=process.argv[3]) {
    if(!site) throw Error('Usage: node '+process.argv[1]+' SITE [PIN]');
    const dir=join(site,'wasm');
    const [wasm,pin]=await Promise.all([
        readFile(join(dir,'wisp.wasm')),
        readFile(pinPath || join(dir,'checkbox.pin.json'))
    ]);
    return {wasm,pin,story:'catalog'};
}
