// The map: a floating shelf with the surface precinct on top and the sealed undercroft beneath.
import * as THREE from 'three';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';
import { ShaderPass } from 'three/addons/postprocessing/ShaderPass.js';
import { OutputPass } from 'three/addons/postprocessing/OutputPass.js';
import { build, shard, stele, glow, TIME } from './forms.js';
import { C, FAMILY_COLOR, STATUS, shown } from './palette.js';

export const UNDER_Y = -19;
const R = 80;
const hex = (c) => new THREE.Color(c);
const edgeR = (a) => R * (1 + 0.05 * Math.sin(3 * a + 1) + 0.035 * Math.sin(7 * a + 2.3) + 0.02 * Math.sin(13 * a));
const ease = (k) => 1 - Math.pow(1 - Math.min(1, Math.max(0, k)), 3);
const NOISE = `float hash3(vec3 p){ p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float noise3(vec3 x){ vec3 i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(mix(hash3(i), hash3(i + vec3(1,0,0)), f.x), mix(hash3(i + vec3(0,1,0)), hash3(i + vec3(1,1,0)), f.x), f.y),
             mix(mix(hash3(i + vec3(0,0,1)), hash3(i + vec3(1,0,1)), f.x), mix(hash3(i + vec3(0,1,1)), hash3(i + vec3(1,1,1)), f.x), f.y), f.z); }
float fbm(vec3 p){ float a = 0.5, s = 0.0; for (int i = 0; i < 5; i++) { s += a * noise3(p); p *= 2.03; a *= 0.5; } return s; }`;

export function createScene(canvas, labelHost, on) {
  const renderer = new THREE.WebGLRenderer({ canvas, antialias: true, powerPreference: 'high-performance' });
  const low = new URLSearchParams(location.search).get('q') === 'low';     // ?q=low: one sample, one pixel per point, small shadows
  renderer.setPixelRatio(low ? 1 : Math.min(window.devicePixelRatio, 2));
  renderer.shadowMap.enabled = true; renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  renderer.toneMapping = THREE.ACESFilmicToneMapping; renderer.toneMappingExposure = 1.3;
  const scene = new THREE.Scene(); scene.fog = new THREE.FogExp2(0x070a18, 0.0052);
  const camera = new THREE.PerspectiveCamera(40, 1, 1, 3000);
  const size = new THREE.Vector2(1, 1);

  // ------------------------------------------------------------ light
  scene.add(new THREE.HemisphereLight(0x7f97ea, 0x1a1026, 1.7));
  const moon = new THREE.DirectionalLight(0xa9bcff, 2.4); moon.position.set(-80, 120, -50); moon.castShadow = true;
  Object.assign(moon.shadow.camera, { left: -100, right: 100, top: 100, bottom: -100, near: 20, far: 320 }); moon.shadow.mapSize.set(low ? 1024 : 2048, low ? 1024 : 2048); moon.shadow.bias = -0.0008; moon.shadow.normalBias = 0.6;
  scene.add(moon); const warm = new THREE.DirectionalLight(0xff6a3a, 1.3); warm.position.set(90, 35, 100); scene.add(warm);
  const fill = new THREE.DirectionalLight(0x4fd0ff, 0.8); fill.position.set(60, 70, 90); scene.add(fill);

  // ------------------------------------------------------------ sky, sea, motes
  const sky = new THREE.Mesh(new THREE.SphereGeometry(1800, 48, 24), new THREE.ShaderMaterial({
    side: THREE.BackSide, fog: false, depthWrite: false, uniforms: { uTime: TIME },
    vertexShader: 'varying vec3 vDir; void main(){ vDir = position; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
    fragmentShader: `uniform float uTime; varying vec3 vDir; ${NOISE}
      void main(){ vec3 d = normalize(vDir); float h = clamp(d.y * 0.5 + 0.5, 0.0, 1.0);
        vec3 col = mix(vec3(0.04, 0.055, 0.14), vec3(0.008, 0.01, 0.028), smoothstep(0.45, 1.0, h));
        col += vec3(0.12, 0.07, 0.26) * smoothstep(0.62, 0.47, h) * 0.55;
        col += vec3(0.30, 0.11, 0.50) * pow(fbm(d * 3.0 + vec3(0.0, uTime * 0.004, 0.0)), 3.0) * smoothstep(0.4, 0.9, h);
        col += vec3(0.04, 0.30, 0.38) * pow(fbm(d * 5.0 + 7.0), 4.0) * 0.9;
        float st = hash3(floor(d * 240.0)); col += vec3(0.9, 0.95, 1.0) * step(0.9974, st) * (0.6 + 0.4 * sin(uTime * 2.0 + st * 90.0)) * smoothstep(0.45, 0.6, h);
        vec3 md = normalize(vec3(-0.5, 0.33, -0.8)); float m = dot(d, md); float disc = smoothstep(0.9950, 0.9957, m);
        float shade = smoothstep(0.9940, 0.9972, dot(d, normalize(md + vec3(0.045, 0.012, 0.0))));
        float crater = noise3(d * 60.0) * 0.25;
        col = mix(col, vec3(0.72, 0.80, 1.0) * (0.12 + 1.05 * (1.0 - shade) - crater * (1.0 - shade)), disc);
        col += vec3(0.30, 0.42, 0.95) * pow(max(m, 0.0), 160.0) * 0.4;
        gl_FragColor = vec4(col, 1.0); }`,
  }));
  scene.add(sky);
  const sea = new THREE.Mesh(new THREE.PlaneGeometry(3000, 3000), new THREE.ShaderMaterial({
    uniforms: { uTime: TIME }, transparent: true, depthWrite: false, fog: false,
    vertexShader: 'varying vec3 vW; void main(){ vW = (modelMatrix * vec4(position, 1.0)).xyz; gl_Position = projectionMatrix * viewMatrix * vec4(vW, 1.0); }',
    fragmentShader: `uniform float uTime; varying vec3 vW;
      void main(){ vec2 P = vW.xz; float r = length(P);
        float v = sin(P.x * 0.030 + sin(P.y * 0.020 + uTime * 0.20) * 2.2) * sin(P.y * 0.026 + sin(P.x * 0.017 - uTime * 0.14) * 2.2);
        float w = sin(P.x * 0.011 - uTime * 0.05) * sin(P.y * 0.013 + uTime * 0.04);
        float l = smoothstep(0.05, 0.0, abs(v)) + smoothstep(0.03, 0.0, abs(w)) * 0.6;
        vec3 col = mix(vec3(0.10, 0.75, 1.0), vec3(0.55, 0.30, 1.0), 0.5 + 0.5 * sin(P.x * 0.006 + P.y * 0.004));
        float fade = smoothstep(1300.0, 150.0, r);
        gl_FragColor = vec4(col * l * 1.3 + vec3(0.012, 0.02, 0.05), (0.25 + l * 0.75) * fade); }`,
  }));
  sea.rotation.x = -Math.PI / 2; sea.position.y = -95; scene.add(sea);
  {
    const n = 1100, pos = new Float32Array(n * 3), seed = new Float32Array(n);
    for (let i = 0; i < n; i++) { const a = Math.random() * 6.283, r = Math.sqrt(Math.random()) * 120; pos.set([Math.cos(a) * r, Math.random() * 60, Math.sin(a) * r], i * 3); seed[i] = Math.random(); }
    const geo = new THREE.BufferGeometry(); geo.setAttribute('position', new THREE.BufferAttribute(pos, 3)); geo.setAttribute('aSeed', new THREE.BufferAttribute(seed, 1));
    const motes = new THREE.Points(geo, new THREE.ShaderMaterial({
      uniforms: { uTime: TIME }, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending,
      vertexShader: 'attribute float aSeed; uniform float uTime; varying float vA; varying float vS; void main(){ vec3 p = position; p.y = mod(p.y + uTime * (0.5 + aSeed * 1.5), 64.0) - 26.0; p.x += sin(uTime * 0.3 + aSeed * 40.0) * 1.6; vec4 mv = modelViewMatrix * vec4(p, 1.0); gl_Position = projectionMatrix * mv; gl_PointSize = (1.2 + aSeed * 2.4) * (260.0 / -mv.z); vA = 0.35 + 0.65 * sin(uTime * 1.7 + aSeed * 60.0); vS = aSeed; }',
      fragmentShader: 'varying float vA; varying float vS; void main(){ float a = smoothstep(0.5, 0.0, length(gl_PointCoord - 0.5)); vec3 c = mix(vec3(0.3, 0.9, 1.0), vec3(1.0, 0.55, 0.25), step(0.78, vS)); gl_FragColor = vec4(c * 1.5, a * vA * 0.55); }',
    }));
    motes.frustumCulled = false; scene.add(motes);
  }

  // ------------------------------------------------------------ the shelf
  const deckU = { uTime: TIME, uReveal: { value: 0 }, uSector: { value: Array.from({ length: 6 }, () => new THREE.Vector4(0, 0, 0, 0)) }, uSectorColor: { value: Array.from({ length: 6 }, () => new THREE.Color(0)) }, uSealed: { value: Array.from({ length: 6 }, () => new THREE.Vector3(0, 0, 0)) } };
  const deckMat = new THREE.MeshStandardMaterial({ color: 0x0c1120, metalness: 0.6, roughness: 0.55, transparent: true });
  deckMat.onBeforeCompile = (s) => {
    Object.assign(s.uniforms, deckU);
    s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vWorld;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvWorld = (modelMatrix * vec4(transformed, 1.0)).xyz;');
    s.fragmentShader = s.fragmentShader.replace('#include <common>', `#include <common>
      uniform float uTime; uniform float uReveal; uniform vec4 uSector[6]; uniform vec3 uSectorColor[6]; uniform vec3 uSealed[6]; varying vec3 vWorld;
      float gridLine(vec2 p, float size, float width){ vec2 q = p / size; vec2 g = abs(fract(q - 0.5) - 0.5) / fwidth(q); return 1.0 - min(min(g.x, g.y) / width, 1.0); }
      float hash21(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }`)
      .replace('#include <emissivemap_fragment>', `#include <emissivemap_fragment>
      vec2 P = vWorld.xz; float Rr = length(P);
      float fine = gridLine(P, 2.0, 1.0) * 0.12; float bold = gridLine(P, 10.0, 1.5) * 0.4;
      vec2 cell = floor(P / 10.0); float plate = hash21(cell);
      diffuseColor.rgb *= 0.7 + plate * 0.6;
      vec3 lit = vec3(0.14, 0.50, 0.85) * (fine + bold) * (smoothstep(84.0, 30.0, Rr) * 0.7 + 0.3);
      float trace = step(0.80, hash21(cell + 3.7)) * gridLine(P, 10.0, 2.6) * pow(0.5 + 0.5 * sin(uTime * 1.6 + (P.x + P.y) * 0.3 + plate * 20.0), 3.0);
      lit += vec3(0.2, 0.9, 1.0) * trace * 0.9;
      float rings = smoothstep(0.2, 0.0, abs(Rr - 13.8)) + smoothstep(0.13, 0.0, abs(Rr - 19.0)) * 0.6 + smoothstep(0.1, 0.0, abs(Rr - 21.2)) * 0.35;
      lit += vec3(1.0, 0.40, 0.2) * rings;
      for (int i = 0; i < 6; i++) { float d = length(P - uSector[i].xy); lit += uSectorColor[i] * smoothstep(uSector[i].z, 0.0, d) * (0.05 + fine * 1.2 + bold * 0.6); }
      for (int i = 0; i < 6; i++) { if (uSealed[i].z > 0.0) { float d = length(P - uSealed[i].xy); float k = fract(uTime * 0.22 + float(i) * 0.31);
        lit += vec3(0.62, 0.45, 1.0) * (smoothstep(0.5, 0.0, abs(d - uSealed[i].z * k)) * (1.0 - k) * 0.9 + smoothstep(uSealed[i].z, 0.0, d) * 0.16) * (1.0 - uReveal); } }
      lit += vec3(0.25, 0.8, 1.0) * smoothstep(74.0, 79.0, Rr) * 0.55;
      totalEmissiveRadiance += lit * mix(1.0, 1.5, uReveal);
      float deckA = mix(1.0, clamp(0.03 + (fine * 2.4 + bold * 1.3 + rings) * 0.8, 0.0, 0.7), uReveal);`)
      .replace('#include <dithering_fragment>', '#include <dithering_fragment>\ngl_FragColor.a *= deckA;');
  };
  const outline = new THREE.Shape(); const RIM = 128;
  for (let i = 0; i <= RIM; i++) { const a = i / RIM * Math.PI * 2, r = edgeR(a); if (i) outline.lineTo(Math.cos(a) * r, -Math.sin(a) * r); else outline.moveTo(r, 0); }
  const deck = new THREE.Mesh(new THREE.ShapeGeometry(outline, 1), deckMat); deck.rotation.x = -Math.PI / 2; deck.receiveShadow = true; scene.add(deck);
  const rockMat = new THREE.MeshStandardMaterial({ color: 0x141a30, roughness: 0.95, metalness: 0.1, flatShading: true, transparent: true });
  {
    const levels = [[0, 1], [-5, 0.97], [-14, 0.9], [-30, 0.66], [-52, 0.34], [-74, 0.06]], seg = 64, v = [], idx = [];
    levels.forEach(([y, k], li) => { for (let i = 0; i < seg; i++) { const a = i / seg * Math.PI * 2, jitter = li ? 1 + Math.sin(i * 12.9898 + li * 78.233) * 0.07 : 1, r = edgeR(a) * k * jitter; v.push(Math.cos(a) * r, y + (li ? Math.sin(i * 4.1 + li) * 1.6 : 0), Math.sin(a) * r); } });
    for (let l = 0; l < levels.length - 1; l++) for (let i = 0; i < seg; i++) { const a = l * seg + i, b = l * seg + (i + 1) % seg, c = a + seg, d = b + seg; idx.push(a, b, c, b, d, c); }
    const geo = new THREE.BufferGeometry(); geo.setAttribute('position', new THREE.Float32BufferAttribute(v, 3)); geo.setIndex(idx); geo.computeVertexNormals();
    const rock = new THREE.Mesh(geo, rockMat); rock.position.y = -0.05; scene.add(rock);
    for (const [y, k, op] of [[-2.4, 0.985, 0.8], [-6.5, 0.965, 0.35]]) {
      const pts = []; for (let i = 0; i <= RIM; i++) { const a = i / RIM * Math.PI * 2; pts.push(new THREE.Vector3(Math.cos(a) * edgeR(a) * k, y, Math.sin(a) * edgeR(a) * k)); }
      scene.add(new THREE.Line(new THREE.BufferGeometry().setFromPoints(pts), new THREE.LineBasicMaterial({ color: hex(C.cyan).multiplyScalar(1.3), transparent: true, opacity: op, toneMapped: false })));
    }
  }
  const surface = new THREE.Group(), under = new THREE.Group(), ghosts = new THREE.Group(), fx = new THREE.Group(), far = new THREE.Group();
  scene.add(surface, under, ghosts, fx, far); under.visible = ghosts.visible = false;
  const underFloor = new THREE.Mesh(new THREE.CircleGeometry(62, 72), new THREE.ShaderMaterial({
    uniforms: { uTime: TIME }, transparent: true, depthWrite: false,
    vertexShader: 'varying vec3 vW; void main(){ vW = (modelMatrix * vec4(position, 1.0)).xyz; gl_Position = projectionMatrix * viewMatrix * vec4(vW, 1.0); }',
    fragmentShader: `uniform float uTime; varying vec3 vW;
      float gl2(vec2 p, float s, float w){ vec2 q = p / s; vec2 g = abs(fract(q - 0.5) - 0.5) / fwidth(q); return 1.0 - min(min(g.x, g.y) / w, 1.0); }
      void main(){ vec2 P = vW.xz; float r = length(P); float g = gl2(P, 3.0, 1.0) * 0.07 + gl2(P, 12.0, 1.4) * 0.28;
        float wave = smoothstep(1.2, 0.0, abs(r - mod(uTime * 6.0, 70.0))) * 0.5;
        vec3 col = vec3(0.016, 0.012, 0.04) + vec3(0.55, 0.38, 1.0) * (g + wave * 0.5) * (0.35 + 0.65 * smoothstep(62.0, 10.0, r)) + vec3(0.6, 0.4, 1.0) * smoothstep(60.0, 61.8, r);
        gl_FragColor = vec4(col, 0.94 * smoothstep(62.0, 60.5, r) + 0.0); }`,
  }));
  underFloor.rotation.x = -Math.PI / 2; underFloor.position.y = UNDER_Y; under.add(underFloor);

  // ------------------------------------------------------------ post
  const target = new THREE.WebGLRenderTarget(2, 2, { type: THREE.HalfFloatType, samples: low ? 0 : 4 });
  const composer = new EffectComposer(renderer, target);
  composer.addPass(new RenderPass(scene, camera));
  const bloom = new UnrealBloomPass(new THREE.Vector2(2, 2), 0.82, 0.75, 0.9); composer.addPass(bloom);
  const grade = new ShaderPass({
    uniforms: { tDiffuse: { value: null }, uTime: TIME, uUnder: { value: 0 } },
    vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
    fragmentShader: `uniform sampler2D tDiffuse; uniform float uTime; uniform float uUnder; varying vec2 vUv;
      void main(){ vec2 c = vUv - 0.5; float r2 = dot(c, c); vec2 off = c * r2 * 0.012;
        vec3 col = vec3(texture2D(tDiffuse, vUv + off).r, texture2D(tDiffuse, vUv).g, texture2D(tDiffuse, vUv - off).b);
        col *= mix(vec3(1.0), vec3(0.86, 0.80, 1.18), uUnder);
        col *= 1.0 - r2 * 1.15;
        col += (fract(sin(dot(vUv * 913.0 + uTime, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) * 0.018;
        gl_FragColor = vec4(col, 1.0); }`,
  });
  composer.addPass(grade); composer.addPass(new OutputPass());

  // ------------------------------------------------------------ camera rig
  const rig = { x: 0, z: 6, y: 0, dist: 250, yaw: 0.9, gx: 6, gz: -3, gy: 0, gdist: 150, gyaw: 0.62 };
  const keys = new Set();
  function placeCamera() {
    const pitch = 0.60 + 0.34 * Math.min(1, Math.max(0, (rig.dist - 30) / 130));
    const h = Math.sin(pitch) * rig.dist, d = Math.cos(pitch) * rig.dist;
    camera.position.set(rig.x + Math.sin(rig.yaw) * d, rig.y + h, rig.z + Math.cos(rig.yaw) * d);
    camera.lookAt(rig.x, rig.y, rig.z);
  }
  const raycaster = new THREE.Raycaster(); raycaster.layers.set(1);
  const ndc = new THREE.Vector2(), plane = new THREE.Plane(new THREE.Vector3(0, 1, 0), 0), hit = new THREE.Vector3();
  function groundAt(cx, cy) {
    const b = canvas.getBoundingClientRect(); ndc.set(((cx - b.left) / b.width) * 2 - 1, -((cy - b.top) / b.height) * 2 + 1);
    raycaster.setFromCamera(ndc, camera); plane.constant = -rig.y;
    return raycaster.ray.intersectPlane(plane, hit) ? hit.clone() : null;
  }

  // ------------------------------------------------------------ entities
  const buildings = new Map(), units = new Map(), proxies = [], extras = [];
  let model = null, layer = 'surface', reveal = 0, selection = [], hovered = null, clock = 0;
  const yOf = (b) => (b.layer === 'sealed' ? UNDER_Y : 0);
  const shownHere = (e) => (e.layer === 'sealed') === (layer === 'under');

  function label(kind) { const el = document.createElement('div'); el.className = 'tag ' + kind; labelHost.appendChild(el); return el; }
  function proxy(entity, geo, y) {
    const m = new THREE.Mesh(geo, new THREE.MeshBasicMaterial()); m.layers.set(1); m.position.y = y; m.userData.entity = entity; entity.root.add(m); proxies.push(m); return m;
  }

  function addBuilding(p, i) {
    const made = build(p.form, p.color);
    const b = { type: 'building', id: p.id, data: p, layer: p.layer, root: made.group, top: made.top, radius: made.radius, tick: made.tick, x: p.x, z: p.z, rise: 0, riseGoal: 1, delay: 0.5 + i * 0.09, shards: [], tasks: [] };
    b.root.position.set(p.x, yOf(b), p.z); b.root.rotation.y = p.id === 'harness' ? 0 : 0.55 + Math.sin(i * 7.3) * 0.3;   // fronts toward the default camera
    (p.layer === 'sealed' ? under : surface).add(b.root);
    proxy(b, new THREE.CylinderGeometry(b.radius * 0.8, b.radius, b.top, 10), b.top / 2);
    b.el = label('building'); b.el.onclick = () => on.select([b], false); b.el.ondblclick = () => on.focus(b);
    if (p.layer === 'open') {    // the outline the undercroft sees overhead
      const box = new THREE.Box3().setFromObject(b.root), s = box.getSize(new THREE.Vector3()), c = box.getCenter(new THREE.Vector3());
      const g = new THREE.LineSegments(new THREE.EdgesGeometry(new THREE.BoxGeometry(Math.min(s.x, b.radius * 2), Math.min(s.y, b.top), Math.min(s.z, b.radius * 2))), new THREE.LineBasicMaterial({ color: hex(p.color), transparent: true, opacity: 0.28 }));
      g.position.set(c.x, Math.min(s.y, b.top) / 2, c.z); ghosts.add(g);
      if (p.id !== 'harness') b.conduit = conduit(b);
    } else {
      const shaft = new THREE.Mesh(new THREE.CylinderGeometry(0.5, 0.5, -UNDER_Y - b.top, 10, 1, true), new THREE.MeshBasicMaterial({ color: hex(C.violet), transparent: true, opacity: p.beneath ? 0.2 : 0.07, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide }));
      shaft.position.set(p.x, UNDER_Y + b.top + (-UNDER_Y - b.top) / 2, p.z); under.add(shaft);
    }
    buildings.set(p.id, b); return b;
  }

  // A conduit from the sanctum ring to a building, with pulses that run faster the more work waits there.
  const pulseGeo = new THREE.BoxGeometry(1.1, 0.08, 0.34);
  function conduit(b) {
    const len = Math.hypot(b.x, b.z), ux = b.x / len, uz = b.z / len;
    const a = new THREE.Vector3(ux * 13.8, 0.07, uz * 13.8), e = new THREE.Vector3(b.x - ux * (b.radius + 0.2), 0.07, b.z - uz * (b.radius + 0.2));
    const dx = e.x - a.x, dz = e.z - a.z, m = Math.min(Math.abs(dx), Math.abs(dz));
    const elbow = new THREE.Vector3(a.x + Math.sign(dx) * m, 0.07, a.z + Math.sign(dz) * m);
    const pts = [a, elbow, e], strip = new THREE.Group(); surface.add(strip);
    for (let i = 0; i < 2; i++) {
      const d = new THREE.Vector3().subVectors(pts[i + 1], pts[i]); if (d.length() < 0.2) continue;
      const seg = new THREE.Mesh(new THREE.BoxGeometry(d.length(), 0.05, 0.3), new THREE.MeshBasicMaterial({ color: hex(b.data.color).multiplyScalar(0.55), toneMapped: false }));
      seg.position.copy(pts[i]).addScaledVector(d, 0.5); seg.rotation.y = -Math.atan2(d.z, d.x); strip.add(seg);
    }
    const total = a.distanceTo(elbow) + elbow.distanceTo(e);
    const beads = Array.from({ length: 3 }, (_, i) => { const mm = new THREE.Mesh(pulseGeo, glow(b.data.color, 2.4)); strip.add(mm); return { m: mm, k: i / 3 }; });
    return { pts, total, beads, rate: 0.5, strip };
  }
  function along(c, k) {
    const d0 = c.pts[0].distanceTo(c.pts[1]), s = k * c.total;
    const [p, q, t] = s < d0 ? [c.pts[0], c.pts[1], d0 ? s / d0 : 0] : [c.pts[1], c.pts[2], (s - d0) / Math.max(0.001, c.total - d0)];
    return { pos: p.clone().lerp(q, t), yaw: -Math.atan2(q.z - p.z, q.x - p.x) };
  }

  let halo;
  function haloTexture() {
    if (halo) return halo;
    const cv = document.createElement('canvas'); cv.width = cv.height = 64; const g = cv.getContext('2d');
    const grad = g.createRadialGradient(32, 32, 0, 32, 32, 32); grad.addColorStop(0, 'rgba(255,255,255,1)'); grad.addColorStop(0.25, 'rgba(255,255,255,.45)'); grad.addColorStop(1, 'rgba(255,255,255,0)');
    g.fillStyle = grad; g.fillRect(0, 0, 64, 64); return (halo = new THREE.CanvasTexture(cv));
  }
  const TRAIL = 30;
  function addUnit(a, i) {
    const color = FAMILY_COLOR[a.family] || FAMILY_COLOR.visitor, root = new THREE.Group();
    const core = new THREE.Mesh(new THREE.IcosahedronGeometry(0.5, 0), new THREE.MeshBasicMaterial({ color: hex(color).multiplyScalar(2.2), toneMapped: false })); root.add(core);
    const shell = new THREE.LineSegments(new THREE.EdgesGeometry(new THREE.IcosahedronGeometry(0.9, 0)), new THREE.LineBasicMaterial({ color: hex(color).multiplyScalar(1.5), transparent: true, opacity: 0.8, toneMapped: false })); root.add(shell);
    const fins = new THREE.Group(); root.add(fins);
    for (const s of [-1, 1]) { const f = new THREE.Mesh(new THREE.BoxGeometry(0.08, 0.5, 0.9), glow(C.white, 1.4)); f.position.x = s * 1.25; fins.add(f); }
    const glowSprite = new THREE.Sprite(new THREE.SpriteMaterial({ map: haloTexture(), color: hex(color), transparent: true, blending: THREE.AdditiveBlending, depthWrite: false })); glowSprite.scale.setScalar(5); root.add(glowSprite);
    const trailGeo = new THREE.BufferGeometry(); trailGeo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(TRAIL * 3), 3));
    const cols = new Float32Array(TRAIL * 3), cc = hex(color); for (let k = 0; k < TRAIL; k++) { const f = Math.pow(1 - k / TRAIL, 2) * 1.6; cols.set([cc.r * f, cc.g * f, cc.b * f], k * 3); }
    trailGeo.setAttribute('color', new THREE.BufferAttribute(cols, 3));
    const trail = new THREE.Line(trailGeo, new THREE.LineBasicMaterial({ vertexColors: true, transparent: true, blending: THREE.AdditiveBlending, depthWrite: false, toneMapped: false })); trail.frustumCulled = false; fx.add(trail);
    const beam = new THREE.Line(new THREE.BufferGeometry().setFromPoints([new THREE.Vector3(), new THREE.Vector3()]), new THREE.LineBasicMaterial({ color: hex(color).multiplyScalar(2), transparent: true, opacity: 0.9, blending: THREE.AdditiveBlending, depthWrite: false, toneMapped: false })); beam.frustumCulled = false; beam.visible = false; fx.add(beam);
    const spark = new THREE.Sprite(new THREE.SpriteMaterial({ map: haloTexture(), color: hex(C.white), transparent: true, blending: THREE.AdditiveBlending, depthWrite: false })); spark.visible = false; fx.add(spark);
    const u = { type: 'unit', id: a.id, data: a, color, root, core, shell, fins, glowSprite, trail, beam, spark, pos: new THREE.Vector3(), vel: new THREE.Vector3(), phase: i * 1.7, slot: i, order: null, radius: 1.4, layer: 'open' };
    const home = buildings.get(a.station) || buildings.get('harness');
    u.pos.set(home.x + 30 * Math.sin(i), yOf(home) + 60, home.z + 30 * Math.cos(i));
    for (let k = 0; k < TRAIL; k++) trailGeo.attributes.position.setXYZ(k, u.pos.x, u.pos.y, u.pos.z);
    fx.add(root); proxy(u, new THREE.SphereGeometry(1.7, 8, 6), 0);
    u.el = label('unit'); u.el.onclick = () => on.select([u], false);
    units.set(a.id, u); return u;
  }

  // Where a unit wants to be: docked at its station, orbiting the building it works on, or holding an ordered point.
  const goal = new THREE.Vector3();
  function steer(u, t, dt) {
    const a = u.data, working = a.status === 'working';
    const task = working && model.tasks.find((x) => x.id === a.task);
    const b = buildings.get(u.visit?.id || (task && task.project) || a.station) || buildings.get('harness');
    u.layer = b.layer; u.home = b;
    const by = yOf(b);
    if (u.order) goal.set(u.order.x, by + 3.2 + Math.sin(t * 1.4 + u.phase) * 0.3, u.order.z);
    else if (working || u.visit) { const ang = t * 0.55 + u.phase; goal.set(b.x + Math.cos(ang) * (b.radius + 2.6), by + Math.max(3, b.top * 0.55) + Math.sin(t * 1.3 + u.phase) * 0.9, b.z + Math.sin(ang) * (b.radius + 2.6)); }
    else { const peers = [...units.values()].filter((o) => o.home === b && o.data.status !== 'working' && !o.order && !o.visit), k = peers.indexOf(u), ang = -0.6 + k * 0.5 + b.root.rotation.y; goal.set(b.x + Math.sin(ang) * (b.radius + 1.9), by + 1.7 + Math.sin(t * 0.9 + u.phase) * 0.14, b.z + Math.cos(ang) * (b.radius + 1.9)); }
    const flat = Math.hypot(goal.x - u.pos.x, goal.z - u.pos.z);
    if (flat > 9) goal.y = Math.max(goal.y, by + 8 + Math.min(10, flat * 0.12));      // cruise above the roofs
    u.vel.addScaledVector(goal.clone().sub(u.pos), dt * 5.5).multiplyScalar(Math.exp(-dt * 3.2));
    if (u.vel.length() > 46) u.vel.setLength(46);
    u.pos.addScaledVector(u.vel, dt); u.root.position.copy(u.pos);
    const speed = u.vel.length(); if (speed > 0.6) u.root.rotation.y = Math.atan2(u.vel.x, u.vel.z);
    u.shell.rotation.x = t * 1.1 + u.phase; u.shell.rotation.z = t * 0.7; u.fins.rotation.z = t * (working ? 5 : 1.2); u.core.rotation.y = -t * 2;
    const awake = working || u.order || u.visit || speed > 3, lum = awake ? 1 : 0.42;
    u.core.scale.setScalar(lum * (1 + Math.sin(t * 6 + u.phase) * (working ? 0.18 : 0.04))); u.shell.material.opacity = 0.25 + 0.6 * lum; u.glowSprite.scale.setScalar(awake ? 5.5 : 2.4);
    const tp = u.trail.geometry.attributes.position; tp.array.copyWithin(3, 0, (TRAIL - 1) * 3); tp.setXYZ(0, u.pos.x, u.pos.y, u.pos.z); tp.needsUpdate = true;
    const beaming = (working || u.visit) && flat < 4 && !u.order;
    u.beam.visible = u.spark.visible = beaming && shownHere(u);
    if (beaming) {
      const tipX = b.x + Math.sin(t * 2.3 + u.phase) * b.radius * 0.35, tipY = by + b.top * (0.35 + 0.3 * Math.sin(t * 1.1 + u.phase) ** 2), tipZ = b.z + Math.cos(t * 1.9 + u.phase) * b.radius * 0.35;
      const bp = u.beam.geometry.attributes.position; bp.setXYZ(0, u.pos.x, u.pos.y, u.pos.z); bp.setXYZ(1, tipX, tipY, tipZ); bp.needsUpdate = true;
      u.beam.material.opacity = 0.5 + 0.5 * Math.sin(t * 31 + u.phase); u.spark.position.set(tipX, tipY, tipZ); u.spark.scale.setScalar(2.2 + Math.sin(t * 40) * 1.2);
    }
    if (u.visit && (u.visit.until -= dt) <= 0) u.visit = null;
  }

  // ------------------------------------------------------------ selection rings, pulses, arcs
  const ringMat = (color) => new THREE.ShaderMaterial({ uniforms: { uColor: { value: hex(color) }, uTime: TIME }, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending,
    vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
    fragmentShader: 'uniform vec3 uColor; uniform float uTime; varying vec2 vUv; void main(){ vec2 c = vUv - 0.5; float r = length(c) * 2.0; float a = atan(c.y, c.x); float outer = smoothstep(0.035, 0.0, abs(r - 0.92)) * step(0.3, fract(a / 6.2832 * 10.0 + uTime * 0.2)); float inner = smoothstep(0.02, 0.0, abs(r - 0.80)) * 0.45; float fill = smoothstep(0.92, 0.2, r) * 0.05; gl_FragColor = vec4(uColor * 1.9, outer + inner + fill); }' });
  const ringPool = Array.from({ length: 14 }, () => { const m = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), ringMat(C.jade)); m.rotation.x = -Math.PI / 2; m.visible = false; fx.add(m); return m; });
  const hoverRing = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), ringMat(C.white)); hoverRing.rotation.x = -Math.PI / 2; hoverRing.visible = false; fx.add(hoverRing);
  const pulses = [];
  function pulse(id, color = C.white, big = 1) {
    const b = buildings.get(id); if (!b) return;
    const m = new THREE.Mesh(new THREE.RingGeometry(0.9, 1, 64), new THREE.MeshBasicMaterial({ color: hex(color).multiplyScalar(2), transparent: true, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide, toneMapped: false }));
    m.rotation.x = -Math.PI / 2; m.position.set(b.x, yOf(b) + 0.3, b.z); fx.add(m); pulses.push({ m, k: 0, r: (b.radius + 5) * big });
    const col = new THREE.Mesh(new THREE.CylinderGeometry(b.radius * 0.7, b.radius * 0.7, b.top + 6, 24, 1, true), new THREE.MeshBasicMaterial({ color: hex(color), transparent: true, opacity: 0.3, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide, toneMapped: false }));
    col.position.set(b.x, yOf(b) + (b.top + 6) / 2, b.z); fx.add(col); pulses.push({ m: col, k: 0, column: true });
  }
  const arcs = new THREE.Group(); fx.add(arcs); let arcBeads = [];
  function setArcs(list) {   // [{from, to, color}] building ids
    arcs.clear(); arcBeads = [];
    for (const { from, to, color } of list) {
      const a = buildings.get(from), b = buildings.get(to); if (!a || !b || a === b || !shownHere(a) || !shownHere(b)) continue;
      const p0 = new THREE.Vector3(a.x, yOf(a) + a.top, a.z), p2 = new THREE.Vector3(b.x, yOf(b) + b.top, b.z), mid = p0.clone().lerp(p2, 0.5); mid.y += 10 + p0.distanceTo(p2) * 0.22;
      const curve = new THREE.QuadraticBezierCurve3(p0, mid, p2);
      arcs.add(new THREE.Line(new THREE.BufferGeometry().setFromPoints(curve.getPoints(40)), new THREE.LineBasicMaterial({ color: hex(color).multiplyScalar(1.5), transparent: true, opacity: 0.7, toneMapped: false })));
      const bead = new THREE.Mesh(new THREE.SphereGeometry(0.32, 8, 6), glow(C.white, 2.6)); arcs.add(bead); arcBeads.push({ bead, curve, off: Math.random() });
    }
  }

  // ------------------------------------------------------------ world furniture: outposts, plots, steles
  function addOutpost(o) {
    const made = build('outpost', C.steel), x = o.x * 1.42, z = o.z * 1.42, g = new THREE.Group(); g.position.set(x, -4, z);
    const rock = new THREE.Mesh(new THREE.ConeGeometry(7.5, 16, 7), rockMat); rock.rotation.x = Math.PI; rock.position.y = -8; g.add(rock);
    const top = new THREE.Mesh(new THREE.CylinderGeometry(7.5, 7.5, 0.3, 7), new THREE.MeshStandardMaterial({ color: 0x10162a, metalness: 0.5, roughness: 0.6 })); g.add(top);
    made.group.position.y = 0.15; g.add(made.group); far.add(g);
    const e = { type: 'outpost', id: o.id, data: o, layer: 'open', root: g, top: made.top, radius: 5, x, z, tick: made.tick, baseY: -4 };
    proxy(e, new THREE.CylinderGeometry(5, 5, 10, 8), 5); e.el = label('outpost'); e.el.onclick = () => on.select([e], false);
    e.el.innerHTML = `<b>${o.title}</b><i>${o.owner} · ${o.head}</i>`;
    const a = Math.atan2(z, x), edge = new THREE.Vector3(Math.cos(a) * edgeR(-a) * 1.0, 0.2, Math.sin(a) * edgeR(-a));
    const line = new THREE.Line(new THREE.BufferGeometry().setFromPoints([edge, new THREE.Vector3(x, -3.6, z)]), new THREE.LineDashedMaterial({ color: hex(C.steel), dashSize: 1.2, gapSize: 1.6, transparent: true, opacity: 0.5 })); line.computeLineDistances(); far.add(line);
    extras.push(e);
  }
  function addPlot(x, z, text) {     // a place for a teammate's precinct
    const pts = []; for (let i = 0; i <= 6; i++) pts.push(new THREE.Vector3(x + Math.cos(i / 6 * 6.283) * 34, -6, z + Math.sin(i / 6 * 6.283) * 34));
    const line = new THREE.Line(new THREE.BufferGeometry().setFromPoints(pts), new THREE.LineDashedMaterial({ color: hex(C.cyan), dashSize: 3, gapSize: 3, transparent: true, opacity: 0.55, fog: false })); line.computeLineDistances(); far.add(line);
    const col = new THREE.Mesh(new THREE.CylinderGeometry(1.2, 1.2, 120, 12, 1, true), new THREE.MeshBasicMaterial({ color: hex(C.cyan), transparent: true, opacity: 0.06, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide, fog: false })); col.position.set(x, 54, z); far.add(col);
    const e = { type: 'plot', id: 'plot' + x, layer: 'open', root: new THREE.Group(), top: 6, x, z, baseY: -6 }; e.el = label('plot'); e.el.textContent = text; extras.push(e);
  }
  function addStele(k, i, n) {
    const a = Math.PI * 0.32 + (i - (n - 1) / 2) * 0.2, made = stele(C.gold, (k.title || k.id)[0].toUpperCase());
    const e = { type: 'skill', id: k.id, data: k, layer: 'open', root: made.group, top: 4.2, radius: 1.6, x: Math.sin(a) * 17.6, z: Math.cos(a) * 17.6 };
    e.root.position.set(e.x, 0, e.z); e.root.rotation.y = a; surface.add(e.root);
    proxy(e, new THREE.BoxGeometry(2.2, 4.4, 1.6), 2.2); e.el = label('skill'); e.el.textContent = k.title; e.el.onclick = () => on.select([e], false);
    extras.push(e); return e;
  }

  // ------------------------------------------------------------ sync with the model
  function sync(next) {
    const first = !model; model = next;
    if (first) {
      next.sectors.filter((s) => s.id !== 'under' && s.id !== 'core').forEach((s, i) => { if (i < 6) { deckU.uSector.value[i].set(s.x, s.z, 30, 0); deckU.uSectorColor.value[i].set({ shrine: C.cyan, forge: C.verm, docks: C.jade, signal: C.white }[s.id] || C.blue); } });
      next.outposts.forEach(addOutpost);
      addPlot(150, 46, 'OPEN PLOT · a teammate’s node lands here'); addPlot(-152, 58, 'OPEN PLOT · a teammate’s node lands here');
      const open = next.skills.filter((k) => k.layer === 'open'); open.forEach((k, i) => addStele(k, i, open.length));
    }
    next.projects.forEach((p, i) => { const b = buildings.get(p.id) || addBuilding(p, i); b.data = p; b.tasks = next.tasks.filter((t) => t.project === p.id); });
    next.projects.filter((p) => p.layer === 'sealed').forEach((p, i) => { if (i < 6) deckU.uSealed.value[i].set(p.x, p.z, buildings.get(p.id).radius + 3); });
    for (const b of buildings.values()) {
      const mine = next.memories.filter((m) => m.project === b.id);
      while (b.shards.length < mine.length) { const s = shard(b.layer === 'sealed' ? C.violet : C.gold), k = b.shards.length, a = b.root.rotation.y + 2.4 + k * 0.42; s.group.position.set(Math.sin(a) * (b.radius - 0.9), 0, Math.cos(a) * (b.radius - 0.9)); s.group.rotation.y = -b.root.rotation.y; b.root.add(s.group); b.shards.push(s); }
      const tally = { done: 0, active: 0, open: 0, locked: 0, idea: 0 }; for (const t of b.tasks) tally[shown(t)]++;
      b.tally = tally; b.el.innerHTML = `<b>${b.data.title}</b><span class="pips">${['done', 'active', 'open', 'locked', 'idea'].map((s) => `<u class="${s}" style="flex:${tally[s]}"></u>`).join('')}</span>`;
      b.el.style.setProperty('--c', b.data.color);
      if (b.conduit) b.conduit.rate = 0.25 + tally.active * 1.1 + tally.open * 0.12;
    }
    next.agents.forEach((a, i) => { const u = units.get(a.id) || addUnit(a, i); u.data = a; u.el.textContent = a.title; u.el.style.setProperty('--c', u.color); });
  }

  // ------------------------------------------------------------ input
  let drag = null;
  const pickAt = (cx, cy) => {
    const b = canvas.getBoundingClientRect(); ndc.set(((cx - b.left) / b.width) * 2 - 1, -((cy - b.top) / b.height) * 2 + 1); raycaster.setFromCamera(ndc, camera);
    for (const h of raycaster.intersectObjects(proxies, false)) { const e = h.object.userData.entity; if (e.type === 'outpost' || shownHere(e)) return e; }
    return null;
  };
  canvas.addEventListener('pointerdown', (ev) => { canvas.setPointerCapture(ev.pointerId); drag = { x: ev.clientX, y: ev.clientY, button: ev.button, alt: ev.altKey, moved: false, ground: groundAt(ev.clientX, ev.clientY), gx: rig.gx, gz: rig.gz, yaw: rig.gyaw }; });
  canvas.addEventListener('pointermove', (ev) => {
    if (drag) {
      const dx = ev.clientX - drag.x, dy = ev.clientY - drag.y; if (Math.hypot(dx, dy) > 5) drag.moved = true;
      if (!drag.moved) return;
      if (drag.button === 1 || (drag.button === 0 && drag.alt)) rig.gyaw = drag.yaw - dx * 0.006;
      else if (drag.button === 2) { const k = rig.dist * 0.0016, s = Math.sin(rig.yaw), c = Math.cos(rig.yaw); rig.gx = drag.gx - (dx * c + dy * s) * k; rig.gz = drag.gz - (-dx * s + dy * c) * k; }
      else on.box?.(drag.x, drag.y, ev.clientX, ev.clientY, false);
      return;
    }
    const e = pickAt(ev.clientX, ev.clientY); if (e !== hovered) { hovered = e; canvas.style.cursor = e ? 'pointer' : 'default'; }
    on.hover(e, ev.clientX, ev.clientY);
  });
  canvas.addEventListener('pointerup', (ev) => {
    const d = drag; drag = null; if (!d) return;
    if (d.button === 0 && !d.alt) {
      if (d.moved) {
        const b = canvas.getBoundingClientRect(), x0 = Math.min(d.x, ev.clientX), x1 = Math.max(d.x, ev.clientX), y0 = Math.min(d.y, ev.clientY), y1 = Math.max(d.y, ev.clientY), inside = [], v = new THREE.Vector3();
        for (const u of units.values()) { if (!shownHere(u)) continue; v.copy(u.pos).project(camera); const sx = b.left + (v.x * 0.5 + 0.5) * b.width, sy = b.top + (-v.y * 0.5 + 0.5) * b.height; if (v.z < 1 && sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1) inside.push(u); }
        on.box?.(0, 0, 0, 0, true); on.select(inside, ev.shiftKey);
      } else on.select(pickAt(ev.clientX, ev.clientY) ? [pickAt(ev.clientX, ev.clientY)] : [], ev.shiftKey);
    } else if (d.button === 2 && !d.moved) on.command(pickAt(ev.clientX, ev.clientY), groundAt(ev.clientX, ev.clientY));
  });
  canvas.addEventListener('dblclick', (ev) => { const e = pickAt(ev.clientX, ev.clientY); if (e) on.focus(e); });
  canvas.addEventListener('contextmenu', (ev) => ev.preventDefault());
  canvas.addEventListener('pointerleave', () => { hovered = null; on.hover(null); });
  canvas.addEventListener('wheel', (ev) => {
    ev.preventDefault(); const before = groundAt(ev.clientX, ev.clientY), k = Math.exp(ev.deltaY * 0.0012), d = Math.min(210, Math.max(26, rig.gdist * k));
    if (before && d !== rig.gdist) { const f = 1 - d / rig.gdist; rig.gx += (before.x - rig.gx) * f * 0.6; rig.gz += (before.z - rig.gz) * f * 0.6; }
    rig.gdist = d;
  }, { passive: false });
  window.addEventListener('keydown', (ev) => { if (!ev.target.closest?.('input,textarea')) keys.add(ev.code); });
  window.addEventListener('keyup', (ev) => keys.delete(ev.code));
  window.addEventListener('blur', () => keys.clear());

  function resize() {
    const w = canvas.clientWidth, h = canvas.clientHeight; if (!w || !h) return;
    size.set(w, h); renderer.setSize(w, h, false); composer.setSize(w, h); camera.aspect = w / h;
    camera.setViewOffset(w, h, 0, Math.min(h * 0.16, 92), w, h);     // the console covers the bottom: centre the map in what is left
    camera.updateProjectionMatrix();
  }
  new ResizeObserver(resize).observe(canvas); resize();

  // ------------------------------------------------------------ frame
  const v = new THREE.Vector3();
  function place(el, x, y, z, on2, extra = '') {
    v.set(x, y, z).project(camera);
    if (!on2 || v.z > 1 || Math.abs(v.x) > 1.15 || Math.abs(v.y) > 1.2) { el.style.display = 'none'; return; }
    const px = (v.x * 0.5 + 0.5) * size.x; let py = (-v.y * 0.5 + 0.5) * size.y;
    if (el.classList.contains('building')) {
      const w = el.offsetWidth || 120;
      for (let pass = 0; pass < 3; pass++) for (const r of placed) if (Math.abs(r.x - px) < (r.w + w) / 2 && Math.abs(r.y - py) < 30) py = r.y - 31;
      placed.push({ x: px, y: py, w });
    }
    el.style.display = ''; el.style.transform = `translate(-50%, -100%) translate(${px.toFixed(1)}px, ${py.toFixed(1)}px)${extra}`;
  }
  const placed = [];
  let last = performance.now();
  function frame(now) {
    step(Math.min(0.05, (now - last) / 1000)); last = now;
    composer.render();
    requestAnimationFrame(frame);
  }
  function step(dt) {
    clock += dt; TIME.value = clock; const t = clock;
    // camera
    const pan = rig.dist * 0.9 * dt, s = Math.sin(rig.yaw), c = Math.cos(rig.yaw);
    let fx2 = 0, fz2 = 0; if (keys.has('KeyW') || keys.has('ArrowUp')) fz2 -= 1; if (keys.has('KeyS') || keys.has('ArrowDown')) fz2 += 1; if (keys.has('KeyA') || keys.has('ArrowLeft')) fx2 -= 1; if (keys.has('KeyD') || keys.has('ArrowRight')) fx2 += 1;
    rig.gx += (fx2 * c + fz2 * s) * pan; rig.gz += (-fx2 * s + fz2 * c) * pan;
    if (keys.has('KeyQ')) rig.gyaw += dt * 1.2; if (keys.has('KeyE')) rig.gyaw -= dt * 1.2;
    const lim = Math.hypot(rig.gx, rig.gz); if (lim > 120) { rig.gx *= 120 / lim; rig.gz *= 120 / lim; }
    const k = 1 - Math.exp(-dt * 6); rig.x += (rig.gx - rig.x) * k; rig.z += (rig.gz - rig.z) * k; rig.y += (rig.gy - rig.y) * k; rig.yaw += (rig.gyaw - rig.yaw) * k; rig.dist += (rig.gdist - rig.dist) * (1 - Math.exp(-dt * 3.2));
    placeCamera();
    // layers
    const want = layer === 'under' ? 1 : 0; reveal += (want - reveal) * (1 - Math.exp(-dt * 4)); if (Math.abs(want - reveal) < 0.002) reveal = want;
    deckU.uReveal.value = reveal; deckMat.depthWrite = reveal < 0.02; rockMat.opacity = 1 - reveal * 0.93; rockMat.depthWrite = reveal < 0.5; grade.uniforms.uUnder.value = reveal;
    surface.visible = reveal < 0.5; ghosts.visible = !surface.visible; under.visible = reveal > 0.02; moon.castShadow = reveal < 0.5;
    // buildings
    placed.length = 0;
    for (const b of buildings.values()) {
      b.tick(t, dt);
      if (t > b.delay) b.rise += (b.riseGoal - b.rise) * (1 - Math.exp(-dt * 3.5));
      const r = ease(b.rise); b.root.scale.set(0.6 + 0.4 * r, Math.max(0.001, r), 0.6 + 0.4 * r); b.root.visible = b.rise > 0.004;
      b.shards.forEach((sh, i) => sh.tick(t, i));
      if (b.conduit) { b.conduit.strip.visible = b.rise > 0.5; for (const bead of b.conduit.beads) { bead.k = (bead.k + dt * b.conduit.rate * 14 / b.conduit.total) % 1; const p = along(b.conduit, bead.k); bead.m.position.copy(p.pos); bead.m.rotation.y = p.yaw; } }
      place(b.el, b.x, yOf(b) + b.top * r + 1.6, b.z, shownHere(b) && b.rise > 0.3);
    }
    for (const e of extras) { e.tick?.(t, dt); place(e.el, e.x, (e.baseY ?? 0) + e.top + 1, e.z, layer === 'surface' && (e.type !== 'skill' || rig.dist < 120)); }
    for (const u of units.values()) {
      steer(u, t, dt); const vis = shownHere(u); u.root.visible = u.trail.visible = vis;
      place(u.el, u.pos.x, u.pos.y + 1.8, u.pos.z, vis && (u.data.status === 'working' || selection.includes(u) || hovered === u || rig.dist < 70));
    }
    // rings
    ringPool.forEach((m, i) => { const e = selection[i]; m.visible = !!e && (e.type === 'outpost' || shownHere(e)); if (m.visible) { const y = e.type === 'unit' ? (e.home ? yOf(e.home) : 0) + 0.25 : (e.baseY ?? (e.layer === 'sealed' ? UNDER_Y : 0)) + 0.35; m.position.set(e.type === 'unit' ? e.pos.x : e.x, y, e.type === 'unit' ? e.pos.z : e.z); m.scale.setScalar((e.radius || 2) + 1.4); m.material.uniforms.uColor.value.set(e.type === 'unit' ? e.color : C.jade); } });
    hoverRing.visible = !!hovered && !selection.includes(hovered); if (hoverRing.visible) { const e = hovered; hoverRing.position.set(e.type === 'unit' ? e.pos.x : e.x, e.type === 'unit' ? (e.home ? yOf(e.home) : 0) + 0.25 : (e.baseY ?? (e.layer === 'sealed' ? UNDER_Y : 0)) + 0.3, e.type === 'unit' ? e.pos.z : e.z); hoverRing.scale.setScalar((e.radius || 2) + 1.2); }
    for (let i = pulses.length - 1; i >= 0; i--) { const p = pulses[i]; p.k += dt * (p.column ? 1.4 : 0.9); if (p.k >= 1) { fx.remove(p.m); p.m.geometry.dispose(); pulses.splice(i, 1); continue; } if (p.column) { p.m.material.opacity = 0.3 * (1 - p.k); p.m.scale.set(1 + p.k * 0.3, 1, 1 + p.k * 0.3); } else { p.m.scale.setScalar(1 + ease(p.k) * p.r); p.m.material.opacity = 1 - p.k; } }
    for (const a of arcBeads) a.bead.position.copy(a.curve.getPoint((t * 0.35 + a.off) % 1));
    on.frame?.(t, dt);
  }
  requestAnimationFrame(frame);

  return {
    sync, pulse, setArcs, buildings, units, rig, R, edgeR,
    setLayer(next) { layer = next; rig.gy = next === 'under' ? UNDER_Y : 0; if (next === 'under') rig.gdist = Math.min(rig.gdist, 96); arcs.clear(); arcBeads = []; },
    get layer() { return layer; },
    setSelection(list) { selection = list; },
    flyTo(x, z, dist) { rig.gx = x; rig.gz = z; if (dist) rig.gdist = dist; },
    setBuilt(id, built, instant) { const b = buildings.get(id); if (b) { b.riseGoal = built ? 1 : 0; b.delay = 0; if (instant) b.rise = b.riseGoal; } },
    visit(agentId, projectId, seconds = 6) { const u = units.get(agentId), b = buildings.get(projectId); if (u && b) { u.visit = { id: projectId, until: seconds }; u.order = null; } },
    order(u, point) { u.order = point ? { x: point.x, z: point.z } : null; u.visit = null; },
    warp(seconds) { for (let i = 0; i < seconds * 30; i++) step(1 / 30); composer.render(); },   // run ahead: for a throttled tab and for tests
    corners() { const b = canvas.getBoundingClientRect(); return [[b.left, b.top], [b.right, b.top], [b.right, b.bottom], [b.left, b.bottom]].map(([x, y]) => groundAt(x, y)); },
    extras,
  };
}
