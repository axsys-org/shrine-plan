// Run an exported, pure PLAN program with Enki's read-only bundle store.
// The same code runs in a browser or Node. Each argument is one UTF-8 cord.
const encoder = new TextEncoder();
const decoder = new TextDecoder();

export async function openPlanProgram({wasm, pin, observer, display=false}) {
  const data = new Uint8Array(pin);
  const packed = decoder.decode(data.subarray(0,4)) === 'SILO';
  const bundle = packed ? {entry:'goo_stage/program'} : JSON.parse(decoder.decode(data));
  if (!packed && (bundle.format !== 'enki-silo-bundle-v1' || !/^[a-f0-9]{64}$/.test(bundle.root)))
    throw new Error('Invalid PLAN closure');

  let api;
  const view = () => new DataView(api.memory.buffer);
  const bytes = () => new Uint8Array(api.memory.buffer);
  const read = (ptr, len) => decoder.decode(bytes().subarray(ptr, ptr + len));
  const emptyVector = (count, len) => {
    view().setUint32(count, 0, true);
    view().setUint32(len, 0, true);
    return 0;
  };
  const wasmModule = await WebAssembly.compile(wasm);
  let diagnostics = '';
  const wasi = {
    environ_sizes_get: emptyVector, environ_get: () => 0,
    fd_close: () => 8, fd_seek: () => 8,
    clock_time_get: (id, precision, pointer) => {
      view().setBigUint64(pointer, BigInt(Date.now()) * 1000000n, true);
      return 0;
    },
    fd_write: (fd, iovs, count, written) => {
      let total = 0;
      for (let i = 0; i < count; i++) {
        const base = view().getUint32(iovs + i * 8, true);
        const len = view().getUint32(iovs + i * 8 + 4, true);
        diagnostics += read(base, len);
        total += len;
      }
      view().setUint32(written, total, true);
      return 0;
    },
    proc_exit: code => { throw new Error('Wisp exited (' + code + '): ' + diagnostics); },
  };
  // WASM externref imports create only browser-owned values. The public
  // bundle reader remains usable by mounts without a compiled scene.
  // A caller can edit its copy, including nested bindings and clips.
  function copyNode(value) {
    if (value === null || typeof value !== 'object') return value;
    if (Array.isArray(value)) return value.map(copyNode);
    const out = {...value};
    for (const key of Object.keys(out))
      if (typeof out[key] === 'object') out[key] = copyNode(out[key]);
    return out;
  }
  const scene = {
    value: (tag,n) => tag===0 ? [] : tag===1 ? !!n : tag===2 ? null : tag===4 ? {} : n,
    text: read, decimal: Number, push: (a,x) => a.push(x), join: (a,b) => a+b,
    copy: (array,i) => copyNode(array[i]),
    put(obj,key,value) {
      if (key==='__proto__') Object.defineProperty(obj,key,{value,enumerable:true,writable:true,configurable:true});
      else obj[key]=value;
    },
    failed: () => { throw error(); },
  };
  api = (await WebAssembly.instantiate(wasmModule, {wasi_snapshot_preview1: wasi,scene})).exports;

  api._initialize();

  function withAllocations(fn) {
    const allocations = [];
    function allocate(data) {
      const len = Math.max(1, data.length);
      const ptr = api.malloc(len);
      if (!ptr) throw new Error('Wisp memory allocation failed');
      allocations.push(ptr);
      bytes().set(data, ptr);
      return ptr;
    }
    try { return fn(allocate); }
    finally { for (const ptr of allocations.reverse()) api.free(ptr); }
  }

  const error = () => {
    const ptr = api.pin_error();
    const end = bytes().indexOf(0, ptr);
    return new Error(read(ptr, end - ptr) + diagnostics);
  };
  const payload = packed ? data : Uint8Array.from(atob(bundle.bundle), c=>c.charCodeAt(0));
  withAllocations(alloc => {
    const hash = packed ? 0 : alloc(Uint8Array.from(bundle.root.match(/../g), h=>parseInt(h,16)));
    if (api.pin_open(alloc(payload), payload.length, hash)) throw error();
  });
  const program = {
    call: (...args) => invoke(args),
    query: api.pin_frame ? (...args) => invoke(args,0) : undefined,
    frame: display ? (...args) => invoke(args,observer?2:1) : undefined,
    pin: bundle.root, entry: bundle.entry,
    // Pages reference pins by content hash. Only child indexes cross into WASM.
    inspectPin(path=[],start=0) {
      if (!api.pin_inspect) throw Error('Rebuild wisp.wasm for pin inspection');
      const ordinal = n => Number.isInteger(n) && n >= 0 && n <= 0xffffffff;
      if (!Array.isArray(path) || path.length>256 || !Array.from(path).every(ordinal) || !ordinal(start))
        throw RangeError('Invalid pin path');
      return withAllocations(alloc=>{
        const ptr=alloc(new Uint8Array(Uint32Array.from(path).buffer));
        if(api.pin_inspect(path.length,ptr,start)) throw error();
        const base=api.pin_output(), size=api.pin_output_size();
        const hashAt=offset=>Array.from(bytes().subarray(base+offset,base+offset+32),
          b=>b.toString(16).padStart(2,'0')).join('');
        const word=offset=>view().getUint32(base+offset,true);
        return {hash:hashAt(0),count:word(32),kind:['atom','law','application'][word(36)],arity:word(40),
          start,parts:Array.from({length:(size-44)/32},(_,i)=>hashAt(44+i*32))};
      });
    },
    close: () => api.pin_close(),
  };
  if (packed) program.pin=program.inspectPin().hash;
  return program;

  function invoke(args, mode) {
    if (args.some(s => typeof s !== 'string' || s.includes('\0')))
      throw new TypeError('PLAN arguments must be strings without NUL bytes');
    diagnostics = '';
    return withAllocations(alloc => {
      const cstring = s => alloc(encoder.encode(s + '\0'));
      const pointers = args.map(cstring);
      const argv = alloc(new Uint8Array(Math.max(1, args.length) * 4));
      pointers.forEach((ptr, i) => view().setUint32(argv + 4 * i, ptr, true));
      observer?.pinStart?.();
      if (mode!==undefined) {
        const result=api.pin_frame(args.length,argv,mode);
        observer?.pinEnd?.();
        if (mode && result.items) {
          const ptr=api.pin_list();
          result.display=bytes().slice(ptr,ptr+api.pin_bytes());
        }
        return result;
      }
      if (api.pin_call(args.length, argv)) throw error();
      observer?.pinEnd?.();
      return read(api.pin_output(), api.pin_output_size());
    });
  }
}
