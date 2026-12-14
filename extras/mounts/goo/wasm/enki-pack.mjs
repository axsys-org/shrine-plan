// Publish a Foil entry with the checkout's own bootstrap and the lockfile's Wisp.
import {spawnSync} from 'node:child_process';
import {copyFileSync, cpSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {dirname, join, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const [wispArg, output, ...args] = process.argv.slice(2);
const [moduleName, entry, option] = args;
const tests = output === '--test';
const nativeGallery = option === '--factory' && process.env.GOO_PACK;
const sourcePath = /^[A-Za-z_][A-Za-z0-9_]*(?:\/[A-Za-z_][A-Za-z0-9_]*)*$/;
if (!wispArg || !output || (tests ? !args.length || !args.every(name=>sourcePath.test(name)) :
    !sourcePath.test(moduleName ?? '') || !sourcePath.test(entry ?? '') ||
    (option !== undefined && !['--factory','--workspace','--kernel'].includes(option)) || args.length > 3)) {
    throw Error('Usage: enki-pack.mjs WISP OUTPUT MODULE ENTRY [--factory | --workspace | --kernel] | WISP --test MODULE...');
}
const root = fileURLToPath(new URL('../../../../', import.meta.url));
const mounts = join(root, 'extras/mounts');
const wisp = resolve(wispArg);
const work = mkdtempSync(join(tmpdir(), 'foil-export-'));
const source = join(work, 'src');

function run(tool, args, saveAndWait = false, input = '') {
    const {status, error, stdout, stderr} = spawnSync(tool, args, {
        cwd: work, encoding: 'utf8', timeout: tests ? 900000 : 300000, maxBuffer: 16 << 20, input,
    });
    if (error) throw error;
    // Save commits the pin before the export actor waits for another message.
    if (saveAndWait ? status !== 1 || !stderr.includes('deadlock') : status !== 0)
        throw Error(tool + ' exited ' + status + '\n' + (stdout + stderr).slice(-8000));
    return input ? stdout + stderr : stdout;
}

function mountSources() {
    cpSync(join(root, 'src'), source, {recursive: true, preserveTimestamps: true});
    const seen = new Set();
    function visit(name) {
        if (!/^[a-z][a-z0-9_-]*$/.test(name)) throw Error('Invalid Foil mount '+name);
        if (seen.has(name)) return;
        seen.add(name);
        const mount = join(mounts, name);
        const descriptor = JSON.parse(readFileSync(join(mount, 'mount.json'), 'utf8'));
        for (const dependency of descriptor.dependencies ?? []) visit(dependency);
        function install(relative, leaf) {
            const path = join(source, relative);
            if (!path.startsWith(source+'/') || !/^[\w.-]+$/.test(leaf)) throw Error('Invalid mount path '+leaf);
            mkdirSync(dirname(path), {recursive: true});
            copyFileSync(join(mount, leaf), path);
        }
        for (const [path, leaf] of Object.entries(descriptor.files ?? {})) {
            if (path.startsWith('src/')) install(path.slice(4), leaf);
        }
        for (const [mod, leaf] of Object.entries({...descriptor.modules, ...descriptor.tests})) {
            install('foil/' + mod + '.foil', leaf);
        }
        for (const leaf of readdirSync(mount)) {
            if (leaf.endsWith('.rvr')) install('reaver/' + leaf, leaf);
        }
    }
    visit(process.env.FOIL_MOUNT || 'goo');
}

function exportEntry() {
    const names = entry.split('/').map(s => JSON.stringify(s)).join(' ');
    const shader = process.env.FOIL_SLANG;
    const exportShader = shader ? `(let ((shader (driver:source-entry-val [${JSON.stringify(entry.split('/')[0])} "shader"] subject)))
    (WriteFile "kernel.slang" (Add shader (Bex (Mul 8 (Bytes shader))))))` : '0';
    const program = option ? '(dispatch 0)' : 'dispatch';
    const workspace = option === '--workspace' || option === '--kernel';
    if (workspace) copyFileSync(process.env.ENKI_P6, join(source, 'reaver/viewport-p6.rvr'));
    writeFileSync(join(source, 'export.rvr'), `
(#bind std (#module std))
(#import std)
(#bind opt (#module plangrm))
(Install opt:compileP6)
(#bind src (#module foil-source))
(#bind reef (#module reef))
(#import reef)
(#bind bootstrap (#module foil-bootstrap))
(#bind publication (#module foil-publication))
(#bind context (#module foil-context))
(#bind driver (#module foil-new-env))
;; Match the local publisher in x/eden-boot.rvr. Reflected constructor
;; identities carry these roots into the exported program.
(define compiler (Pin "petafab-export/v1"))
(define core (publication:prepare-system compiler src:read-module bootstrap:system-roots))
(define images (_2 (publication:compile core driver:empty-foil-cache)))
${workspace ? `
(#bind p6 (#module viewport-p6))
;; Compile the selected closure, callees before callers. Keep
;; the laws alongside their P6 rows so the same bundle can run interpreted.
(define (laws found v)
  (cond
    ((IsPin v)
      (If (any (Equal v) found) found
        (let ((body (Unpin v)))
          (If (IsLaw body) (snoc v (laws found body)) (laws found body)))))
    ((IsLaw v) (laws found (Body v)))
    ((IsApp v) (foldl laws (laws found (Hd v)) v))
    (else found)))
(define (workspace ops)
  [ops (map (lambda (law) [law (p6:compileP6 law)]) (laws [] (${option === '--kernel' ? '_0' : '_1'} ops)))])
` : ''}
(define system (context:publication-key (publication:compilation-context core)))
(define (resolve name)
  (define existing (find (lambda (pair) (Equal name (_0 pair))) bootstrap:system-roots))
  (If existing (_1 (_0 existing))
    (Weld [["x" 17] ["ts" "lib"]] (src:module-segments name))))
(define (run ignored)
  (define name ${JSON.stringify(moduleName)})
  (define plan (src:prepare-publication system compiler resolve images (lambda (path) 0) [name]))
  (define built (src:compile (publication:compilation-context plan) driver:empty-foil-cache name))
  (define subject (driver:perc-subject (_1 built)))
  (define dispatch (driver:source-entry-val [${names}] subject))
  (define program ${process.env.FOIL_STAGE?'((driver:source-entry-val ["petafab_reflect" "stage"] subject) '+program+')':program})
  (define bundle ${workspace ? '(workspace program)' : nativeGallery ?
    '[(Pin program) (Pin ((driver:source-entry-val ["goo_stage" "resident"] subject) 0))]' : 'program'})
  (Seq ${exportShader} (Seq (DeepSeq bundle 0) (Seq (Save (Pin bundle)) (Recv 0)))))
(#run (run 0))
`);
    run(wisp, ['--file-root', source, 'snap', 'root', '_', 'export.rvr'], true);
    if (shader) copyFileSync(join(source, 'kernel.slang'), shader);
}

function pack(hash = run(join(dirname(wisp), 'scry'), ['snap', 'root']).trim()) {
    if (!/^[a-f0-9]{64}$/.test(hash)) throw Error('Invalid Wisp root hash');
    run(wisp, ['bundle', '--store', 'snap', '--entry', hash, '-o', 'program']);
    // Enki appends the Silo stream and a versioned trailer to its native host.
    const image = readFileSync(join(work, 'program'));
    const magic = Buffer.from('454e4b49424e444c0100000000000000', 'hex');
    const end = image.lastIndexOf(magic);
    if (end < 0 || image.subarray(end + 24, end + 56).toString('hex') !== hash)
        throw Error('Missing matching Enki bundle trailer');
    const size = Number(image.readBigUInt64LE(end + 16));
    if (!Number.isSafeInteger(size) || size <= 0 || size > end) throw Error('Invalid Enki bundle length');
    const bundle = image.subarray(end - size, end).toString('base64');
    writeFileSync(output, JSON.stringify({format:'enki-silo-bundle-v1',entry,root:hash,bundle}) + '\n');
    console.log('Exported Foil pin', entry, hash, '(' + size + ' bytes of binary PLAN)');
}

try {
    mountSources();
    run('sh', ['-ec', '. "$1"; stage_repl "$2" "$3"', 'stage', join(root, 'x/stage-lib'), wisp, work]);
    if (tests) {
        const modules=args.map(name=>JSON.stringify(name)).join(' ');
        const log=run(wisp,['--file-root',source,'snap','root','_'],false,`
(#bind opt (#module plangrm))
(Install opt:compileP6)
(#bind runner (#module foil-test-runner))
(runner:run 0 "native" [${modules}])
(print "TEST-RUN-DONE")
`);
        const passed=Array.from(log.matchAll(/^\("TEST"\s+"pass"\s+"([^"]+)"/gm),m=>m[1]);
        if (!log.includes('"TEST-RUN-DONE"') || /^\("(ERROR"|TEST"\s+"(fail|error)")/m.test(log) ||
            args.some(mod=>!passed.includes(mod))) {
            const diagnostics=log.split(/(?=^\(")/m).filter(row=>/^\("(?:ERROR|error)"|^\("TEST"\s+"(?:fail|error)"/.test(row));
            throw Error((diagnostics.join('') || log).slice(-12000));
        }
        console.log(passed.length+' native Foil checks passed in '+args.join(', '));
    } else {
        exportEntry();
        if (nativeGallery) {
            // Export only the portable entry to the web. The native bundle also
            // carries the resident step and P6 code for both closures.
            const [root, portable] = run(nativeGallery, ['snap', process.env.GOO_PACK_OUTPUT]).trim().split(' ');
            if (!portable || !/^[a-f0-9]{64}$/.test(root)) throw Error('Invalid compiled gallery root');
            writeFileSync(process.env.GOO_PACK_OUTPUT+'.root', root);
            pack(portable);
        } else pack();
    }
} finally {
    rmSync(work, {recursive: true, force: true});
}
