// Shared by the Node gallery suites. A test still owns its own Wisp instance.
import {readFile} from 'node:fs/promises';
import {join} from 'node:path';

export async function galleryFixture(site=process.argv[2],pinPath=process.argv[3]) {
    if(!site) throw Error('Usage: node '+process.argv[1]+' SITE [PIN]');
    const dir=join(site,'wasm');
    const [wasm,pin]=await Promise.all([
        readFile(join(dir,'wisp.wasm')),
        readFile(pinPath || join(dir,'gallery.p6'))
    ]);
    return {wasm,pin,story:'catalog'};
}

export const requiredRoutes = {
    base: 'accordion alert-dialog avatar button calendar checkbox collapsible color-picker combobox date-picker dialog dock editor getting-started grid-layout history hover-card input link motion nav-stack number-input otp-input pagination plot popover popup progress radio radio-group resizable scrollbar select sheet slider switch table tabs text-selection text-view textarea time-field toast toggle toggle-group toolbar tooltip tree virtual-list'.split(' '),
    component: 'accordion alert alert-dialog attachment avatar badge breadcrumb bubble button button-group calendar carousel chart checkbox clipboard collapsible color-picker combobox command data-table date-picker description-list dialog diff dock dropdown-button editor editor-diff empty focus-trap form grid-layout group-box hover-card icon image input input-group kbd label layout-direction link list live-region marker menu message message-history message-scroller native-menu notification number-input otp-input pagination plot popover progress progress-circle questionnaire radio rating resizable root scrollable searchable-list select separator settings sheet shell shimmer sidebar skeleton slider speech spinner status-bar stepper switch table tabs tag text-view textarea theme time-field title-bar toggle toolbar tooltip tree virtual-list window-border'.split(' '),
};

// Walk the published index so new Goo examples participate automatically.
export async function galleryRoutes(app,viewport) {
    const routes=new Set();
    let page=app.prepare(viewport);
    for (let i=1;;++i) {
        for (const n of page.items) {
            if (!n.action || !n.id.startsWith('catalog/go/')) continue;
            const route=n.id.slice('catalog/go/'.length);
            if (!route || routes.has(route)) throw Error('Invalid or duplicate route '+n.id);
            routes.add(route);
        }
        const next='catalog/list/'+i;
        if (!page.items.some(n=>n.action && n.id===next)) break;
        page=app.prepare(viewport,'activate',next,next);
    }
    for (const [family,names] of Object.entries(requiredRoutes))
        for (const name of names)
            if (!routes.has(family+'/'+name)) throw Error('Missing route '+family+'/'+name);
    return [...routes];
}
