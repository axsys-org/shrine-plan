// Installed only in a paired preview. A standalone frame can still boot.
if(window.frameElement && parent.attachStage) {
    addEventListener('petafab:boot',({detail})=>{
        detail.observer=parent.attachStage(window.name);
    },{once:true});
}
await import('./runtime.mjs');
