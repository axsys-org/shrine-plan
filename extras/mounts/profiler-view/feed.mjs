// Retain one bounded wire reply. Foil chooses the displayed event, resolves
// its dependency graph and owns navigation, including pause and resume.
export function attach(program,{entry,pin}) {
    let status='LIVE', index='', body='', cursor=0, held=false;
    const utf8=new TextEncoder(),byteLength=text=>utf8.encode(text).length;
    const invoke=program.query??((...args)=>JSON.parse(program.call(...args)));
    const idle=()=>status!=='LIVE'||held;
    function query(...args) {
        const reply=invoke(entry,pin,status,index,body,...args);
        if(reply.stream) {
            status=reply.stream;
            held=!!reply.held;
            if(status==='PAUSED') cursor=0;
        }
        return reply;
    }
    function receive(packet) {
        if(idle() || packet.status===204 || packet.status===304) return false;
        if(packet.status===410) { status='OFFLINE'; return true; }
        const {frames,prior}=packet;
        if(packet.status!==200 || !frames?.length || frames.length>32)
            throw Error('Invalid recorder window ('+packet.status+')');
        const next=frames.at(-1).sequence;
        const settled=!frames.some(frame=>frame.pending);
        // Offsets address UTF-8 bytes, including non-ASCII slot names.
        const parts=[JSON.stringify(prior)];
        let offset=byteLength(parts[0]);
        index=JSON.stringify(frames.map(frame=>{
            const text=JSON.stringify(frame), length=byteLength(text);
            const row=[frame.sequence,frame.event,frame.spans[0][3],offset,length];
            parts.push(text);
            offset+=length;
            return row;
        }));
        body=parts.join('');
        if(settled) {
            cursor=next;
            if(packet.frozen) status='FROZEN';
        }
        return true;
    }
    return {program:{...program,query},receive,get idle(){return idle()},get cursor(){return cursor}};
}
