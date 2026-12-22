// The system Chromium path and ANGLE flags only apply to Chromium.
// On Linux run Firefox in a private Wayland display for accelerated WebGL.
import {createRequire} from 'node:module';
const pw=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE || 'playwright');
export const engine=process.env.GOO_BROWSER || 'chromium';
export function launch(browser=engine) {
    if (!['chromium','firefox','webkit'].includes(browser)) throw Error('Unknown test browser '+browser);
    const options={headless:process.env.GOO_HEADED!=='1'};
    if(browser==='chromium') {
        options.executablePath=process.env.CHROMIUM || undefined;
        options.args=process.env.GOO_BROWSER_FLAGS?.split(' ').filter(Boolean) || ['--use-angle=gl'];
    }
    // Keep desktop text zoom from compounding the test's deviceScaleFactor.
    if(browser==='firefox') options.firefoxUserPrefs={'browser.display.os-zoom-behavior':0};
    return pw[browser].launch(options);
}

// A simulated cutout moves content by a full control row on a 390x844 phone.
export async function insetPhone(page) {
    await page.addStyleTag({content:'body { padding:44px 4px 20px 28px }'});
    await page.waitForFunction(()=>document.querySelector('#gallery').height===780*devicePixelRatio);
    return page.locator('#gallery').boundingBox();
}
