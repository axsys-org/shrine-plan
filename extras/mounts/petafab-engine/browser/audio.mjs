export function audioSink(frequencies) {
    let context, master, lowpass, tones, on=false, last=-1;
    function init(){
        context=new AudioContext();
        master=context.createGain();
        master.gain.value=0;
        master.connect(context.destination);
        const buffer=context.createBuffer(2,context.sampleRate*7,context.sampleRate);
        for(let c=0;c<2;c++){
            const data=buffer.getChannelData(c);
            for(let i=0;i<data.length;i++) data[i]=Math.random()*2-1;
        }
        const source=context.createBufferSource();
        source.buffer=buffer;
        source.loop=true;
        lowpass=context.createBiquadFilter();
        lowpass.frequency.value=520;
        source.connect(lowpass).connect(master);
        source.start();
        tones=frequencies.map((hz,i)=>{
            const wave=context.createOscillator(), envelope=context.createGain();
            wave.frequency.value=hz/100;
            envelope.gain.value=.042/(1+i*.4);
            wave.connect(envelope).connect(master);
            wave.start();
            return wave;
        });
    }
    function ping(hz){
        const voice=context.createOscillator(),volume=context.createGain();
        const t=context.currentTime;
        voice.frequency.value=hz;
        volume.gain.setValueAtTime(0,t);
        volume.gain.linearRampToValueAtTime(.065,t+.06);
        volume.gain.exponentialRampToValueAtTime(.0001,t+3.5);
        voice.connect(volume).connect(master);
        voice.start(t);voice.stop(t+3.6);
    }
    return {
        update({sound,tone,cutoff,detune}) {
            if (sound!==on) {
                if(!context) init();
                context.resume();
                on=sound;
                master.gain.setTargetAtTime(on ? .56 : 0,context.currentTime,on ? .36 : .08);
                last=-1;
            }
            if(!on) return;
            if(last!==tone){ping(tone);last=tone;}
            lowpass.frequency.setTargetAtTime(cutoff,context.currentTime,.24);
            for(const wave of tones) wave.detune.setTargetAtTime(-detune,context.currentTime,.6);
        },
        close(){return context?.close();},
        visibility(hidden) {
            if(context && on) hidden?context.suspend():context.resume();
        }
    };
}
