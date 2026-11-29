// Procedural building forms. Each returns { group, top, radius, tick(t, dt) }: no models, no textures on disk.
import * as THREE from 'three';
import { C } from './palette.js';

export const TIME = { value: 0 };
const UP = new THREE.Vector3(0, 1, 0);
const hex = (c) => new THREE.Color(c);

// ---------------------------------------------------------------- materials
const hull = new THREE.MeshStandardMaterial({ color: 0x232c46, metalness: 0.7, roughness: 0.42 });
const hull2 = new THREE.MeshStandardMaterial({ color: 0x3a4870, metalness: 0.6, roughness: 0.45 });
const dark = new THREE.MeshStandardMaterial({ color: 0x0a0d17, metalness: 0.5, roughness: 0.72 });
const glows = new Map();
export function glow(color, k = 1.7) {
  const key = color + k;
  if (!glows.has(key)) glows.set(key, new THREE.MeshBasicMaterial({ color: hex(color).multiplyScalar(k), toneMapped: false }));
  return glows.get(key);
}
function holo(color, opacity = 0.3) {
  return new THREE.MeshBasicMaterial({ color: hex(color), transparent: true, opacity, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide, toneMapped: false });
}
let windowTexture;
function windows(color, k = 1.5) {
  if (!windowTexture) {
    const cv = document.createElement('canvas'); cv.width = cv.height = 128;
    const g = cv.getContext('2d'); g.fillStyle = '#000'; g.fillRect(0, 0, 128, 128);
    for (let y = 0; y < 8; y++) {
      const quiet = Math.random() < 0.3;
      for (let x = 0; x < 8; x++) {
        if (Math.random() < (quiet ? 0.1 : 0.6)) { const v = 110 + Math.random() * 145 | 0; g.fillStyle = `rgb(${v},${v},${v})`; g.fillRect(x * 16 + 2, y * 16 + 5, 12, 6); }
      }
    }
    windowTexture = new THREE.CanvasTexture(cv); windowTexture.wrapS = windowTexture.wrapT = THREE.RepeatWrapping;
  }
  return new THREE.MeshStandardMaterial({ color: 0x1c2540, metalness: 0.7, roughness: 0.45, emissive: hex(color), emissiveMap: windowTexture, emissiveIntensity: k });
}
function shader(color, fragment, extra = {}) {
  return new THREE.ShaderMaterial({
    uniforms: { uColor: { value: hex(color) }, uTime: TIME }, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide,
    vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
    fragmentShader: 'uniform vec3 uColor; uniform float uTime; varying vec2 vUv;\n' + fragment, ...extra,
  });
}
const beamMat = (c) => shader(c, 'void main(){ float a = pow(1.0 - vUv.y, 2.4) * 0.5; a *= 0.7 + 0.3 * sin(vUv.y * 70.0 - uTime * 7.0); gl_FragColor = vec4(uColor * 1.8, a); }');
const scanMat = (c) => shader(c, 'void main(){ float l = step(0.5, fract(vUv.y * 22.0 - uTime * 0.7)); float e = smoothstep(0.0, 0.1, vUv.x) * smoothstep(1.0, 0.9, vUv.x) * smoothstep(0.0, 0.06, vUv.y); float sweep = smoothstep(0.08, 0.0, abs(fract(uTime * 0.25) - vUv.y)); gl_FragColor = vec4(uColor * 1.5, (0.07 + 0.2 * l + sweep * 0.7) * e); }');
const barsMat = (c) => shader(c, 'float h(float n){ return fract(sin(n * 91.7) * 43758.5); } void main(){ float col = floor(vUv.x * 14.0); float lvl = 0.25 + 0.7 * h(col + floor(uTime * 1.6) * 3.1); float bar = step(vUv.y, lvl) * step(0.15, fract(vUv.x * 14.0)); float grid = step(0.92, fract(vUv.y * 10.0)) * 0.25; float edge = step(vUv.x, 0.02) + step(0.98, vUv.x) + step(vUv.y, 0.03) + step(0.97, vUv.y); gl_FragColor = vec4(uColor * 1.5, 0.08 + bar * 0.55 + grid + edge * 0.6); }');

// ---------------------------------------------------------------- geometry helpers
const B = (w, h, d) => new THREE.BoxGeometry(w, h, d);
const Cy = (rt, rb, h, seg = 16, open = false, a0 = 0, a1 = Math.PI * 2) => new THREE.CylinderGeometry(rt, rb, h, seg, 1, open, a0, a1);
const To = (r, tube, arc = Math.PI * 2, seg = 48) => new THREE.TorusGeometry(r, tube, 8, seg, arc);
function add(g, geo, mat, x = 0, y = 0, z = 0) {
  const m = new THREE.Mesh(geo, mat); m.position.set(x, y, z);
  m.castShadow = m.receiveShadow = !mat.transparent && mat !== undefined && !(mat instanceof THREE.MeshBasicMaterial);
  g.add(m); return m;
}
// A box whose window texture tiles by size instead of stretching.
function tower(g, w, h, d, mat, x = 0, y = 0, z = 0, tile = 5) {
  const geo = B(w, h, d); const uv = geo.attributes.uv; const dims = [[d, h], [d, h], [w, d], [w, d], [w, h], [w, h]];
  for (let f = 0; f < 6; f++) for (let i = 0; i < 4; i++) { const k = f * 4 + i; uv.setXY(k, uv.getX(k) * dims[f][0] / tile, uv.getY(k) * dims[f][1] / tile); }
  return add(g, geo, mat, x, y + h / 2, z);
}
function strut(g, a, b, thick, mat) {
  const d = new THREE.Vector3().subVectors(b, a); const m = new THREE.Mesh(B(thick, d.length(), thick), mat);
  m.position.copy(a).addScaledVector(d, 0.5); m.quaternion.setFromUnitVectors(UP, d.clone().normalize()); m.castShadow = true; g.add(m); return m;
}
function trim(g, w, d, y, color, t = 0.09) {   // a glowing rectangle outline
  const m = glow(color);
  add(g, B(w, t, t), m, 0, y, d / 2); add(g, B(w, t, t), m, 0, y, -d / 2);
  add(g, B(t, t, d), m, w / 2, y, 0); add(g, B(t, t, d), m, -w / 2, y, 0);
}
function ring(g, r, y, color, tube = 0.06, k = 1.7) { const m = add(g, To(r, tube), glow(color, k), 0, y, 0); m.rotation.x = Math.PI / 2; return m; }
function pad(g, r, color) {
  add(g, Cy(r, r + 0.5, 0.5, 6), dark, 0, 0.25, 0);
  const line = add(g, new THREE.RingGeometry(r - 0.32, r - 0.18, 6), glow(color, 1.2), 0, 0.52, 0); line.rotation.x = -Math.PI / 2; line.rotation.z = Math.PI / 6;
}
function torii(g, w, h, color, x = 0, z = 0, rot = 0, post = 0.24) {
  const t = new THREE.Group(); t.position.set(x, 0, z); t.rotation.y = rot; g.add(t);
  for (const s of [-1, 1]) { add(t, Cy(post, post * 1.15, h, 8), hull2, s * w / 2, h / 2, 0); add(t, Cy(post * 1.25, post * 1.25, 0.14, 8), glow(color), s * w / 2, h * 0.3, 0); }
  add(t, B(w + post * 7, post * 1.4, post * 2.2), glow(color, 1.5), 0, h, 0);
  add(t, B(w + post * 3, post, post * 1.6), glow(color, 1.1), 0, h - post * 4, 0);
  return t;
}
function wire(geo, color, opacity = 0.9) {
  return new THREE.LineSegments(new THREE.EdgesGeometry(geo), new THREE.LineBasicMaterial({ color: hex(color).multiplyScalar(1.6), transparent: true, opacity, toneMapped: false }));
}

// ---------------------------------------------------------------- the forms
const FORMS = {
  sanctum(g, c, ticks) {
    let y = 0.5;
    for (const [w, h] of [[15, 2.6], [11, 2.6], [7.4, 2.8]]) { tower(g, w, h, w, windows(c, 1.2), 0, y, 0); y += h; trim(g, w + 0.1, w + 0.1, y, c); }
    for (const sx of [-1, 1]) for (const sz of [-1, 1]) { add(g, B(0.9, 7, 0.9), hull2, sx * 6.7, 4, sz * 6.7); add(g, B(1.05, 0.3, 1.05), glow(C.gold, 2), sx * 6.7, 7.6, sz * 6.7); }
    for (let i = 0; i < 4; i++) torii(g, 4.4, 4.6, c, Math.sin(i * Math.PI / 2) * 10.4, Math.cos(i * Math.PI / 2) * 10.4, i * Math.PI / 2);
    const crystal = add(g, new THREE.OctahedronGeometry(1.5), glow(C.gold, 2.2), 0, y + 5, 0); crystal.scale.y = 2.2;
    const r1 = add(g, To(4.8, 0.07), glow(c, 2), 0, y + 5, 0), r2 = add(g, To(3.7, 0.05), glow(C.gold, 1.8), 0, y + 5, 0), r3 = add(g, To(6, 0.04), glow(c, 1.2), 0, y + 5, 0);
    const beam = add(g, Cy(0.3, 1.1, 90, 16, true), beamMat(C.gold), 0, y + 50, 0);
    const lamp = new THREE.PointLight(hex(C.gold), 60, 60, 1.8); lamp.position.set(0, y + 5, 0); g.add(lamp);
    ticks.push((t) => {
      crystal.rotation.y = t * 0.6; crystal.position.y = y + 5 + Math.sin(t * 1.3) * 0.35;
      r1.rotation.set(Math.PI / 2 + Math.sin(t * 0.4) * 0.5, t * 0.5, 0); r2.rotation.set(t * 0.7, 0, Math.PI / 3 + t * 0.3); r3.rotation.set(Math.PI / 2, 0, -t * 0.15);
      beam.rotation.y = t * 0.2;
    });
    return y + 9;
  },
  loom(g, c, ticks) {
    for (const s of [-1, 1]) { tower(g, 2.6, 13, 2.6, windows(c), s * 3.6, 0.5, 0); add(g, B(3, 0.3, 3), glow(c), s * 3.6, 13.6, 0); add(g, Cy(0.05, 0.05, 3, 4), glow(c), s * 3.6, 15.2, 0); }
    const beads = [];
    for (let i = 0; i < 7; i++) {
      const yy = 3 + i * 1.5, z = (i % 3 - 1) * 0.7;
      const curve = new THREE.QuadraticBezierCurve3(new THREE.Vector3(-2.3, yy, z), new THREE.Vector3(0, yy - 1.1, z), new THREE.Vector3(2.3, yy, z));
      g.add(new THREE.Line(new THREE.BufferGeometry().setFromPoints(curve.getPoints(16)), new THREE.LineBasicMaterial({ color: hex(c).multiplyScalar(1.5), transparent: true, opacity: 0.75, toneMapped: false })));
      beads.push({ m: add(g, new THREE.SphereGeometry(0.13, 8, 6), glow(C.white, 2.2)), curve, off: i * 0.37, speed: 0.18 + (i % 3) * 0.07 });
    }
    const frame = new THREE.Group(); trim(frame, 3.4, 3.4, 0, c, 0.12); g.add(frame);
    ticks.push((t) => { for (const b of beads) b.m.position.copy(b.curve.getPoint((t * b.speed + b.off) % 1)); frame.position.y = 7.5 + Math.sin(t * 0.8) * 4; frame.rotation.y = t * 0.6; });
    return 16.5;
  },
  refinery(g, c, ticks) {
    for (const [x, z, h] of [[-2.4, 1.6, 6.4], [2.2, 1.9, 5.2], [0, -2.3, 7.6]]) {
      add(g, Cy(1.9, 1.9, h, 24), hull2, x, 0.5 + h / 2, z); add(g, new THREE.SphereGeometry(1.9, 24, 8, 0, Math.PI * 2, 0, Math.PI / 2), hull2, x, 0.5 + h, z).scale.y = 0.45;
      for (const k of [0.3, 0.75]) { const r = add(g, To(1.93, 0.05), glow(c), x, 0.5 + h * k, z); r.rotation.x = Math.PI / 2; }
    }
    strut(g, new THREE.Vector3(-2.4, 4, 1.6), new THREE.Vector3(2.2, 4, 1.9), 0.3, hull); strut(g, new THREE.Vector3(2.2, 3, 1.9), new THREE.Vector3(0, 3, -2.3), 0.3, hull);
    add(g, Cy(0.22, 0.34, 12, 8), hull, 3.6, 6.5, -2.6);
    const flame = add(g, new THREE.ConeGeometry(0.5, 1.8, 8), glow(C.amber, 2.4), 3.6, 13.3, -2.6);
    ticks.push((t) => { flame.scale.set(1 + Math.sin(t * 17) * 0.15, 1 + Math.sin(t * 11) * 0.3 + Math.sin(t * 23) * 0.12, 1); });
    return 14.5;
  },
  biodome(g, c, ticks) {
    add(g, Cy(5, 5.3, 1, 32), hull2, 0, 1, 0); ring(g, 5.05, 1.52, c);
    const dome = new THREE.SphereGeometry(4.7, 28, 14, 0, Math.PI * 2, 0, Math.PI / 2);
    add(g, dome, new THREE.MeshStandardMaterial({ color: hex(c), transparent: true, opacity: 0.14, emissive: hex(c), emissiveIntensity: 0.35, roughness: 0.1, metalness: 0.3, side: THREE.DoubleSide, depthWrite: false }), 0, 1.5, 0);
    const lattice = new THREE.LineSegments(new THREE.WireframeGeometry(new THREE.SphereGeometry(4.72, 10, 5, 0, Math.PI * 2, 0, Math.PI / 2)), new THREE.LineBasicMaterial({ color: hex(c), transparent: true, opacity: 0.35 }));
    lattice.position.y = 1.5; g.add(lattice);
    add(g, Cy(0.22, 0.42, 2.6, 6), hull, 0, 2.8, 0);
    const leaves = [[0, 4.4, 0, 1.3], [1, 3.9, 0.4, 0.9], [-0.9, 4, -0.5, 0.95], [0.2, 3.7, -1, 0.8], [-0.3, 3.6, 1, 0.8]].map(([x, y, z, r]) => add(g, new THREE.IcosahedronGeometry(r, 0), glow(c, 1.15), x, y, z));
    ticks.push((t) => leaves.forEach((l, i) => { l.rotation.y = t * 0.3 + i; l.scale.setScalar(1 + Math.sin(t * 1.4 + i * 1.7) * 0.06); }));
    return 7.4;
  },
  forge(g, c, ticks) {
    tower(g, 7, 4, 5.6, windows(c), 0, 0.5, 0); add(g, B(8.6, 1, 4.2), hull2, 0, 5, 0); trim(g, 8.6, 4.2, 5.52, c);
    add(g, B(7.4, 0.22, 0.8), glow(C.amber, 2.4), 0, 0.72, 3.3);
    add(g, Cy(0.7, 0.95, 8, 10), hull, 2.7, 4.5, -1.7); ring(g, 0.75, 8.5, C.amber, 0.08, 2.2);
    const piston = add(g, B(1.6, 3.2, 1.6), hull2, -1.8, 8, 0); const face = add(g, B(1.7, 0.2, 1.7), glow(C.amber, 2), -1.8, 6.4, 0);
    ticks.push((t) => { const k = Math.pow(Math.abs(Math.sin(t * 1.6)), 6); piston.position.y = 8.6 - k * 1.4; face.position.y = 7 - k * 1.4; });
    return 11;
  },
  foundry(g, c, ticks) {
    tower(g, 10, 5, 7, windows(c), 0, 0.5, 0);
    for (let i = 0; i < 3; i++) { const s = add(g, B(3.5, 0.3, 7.2), hull2, -3.3 + i * 3.3, 6.3, 0); s.rotation.z = 0.5; add(g, B(0.12, 1.5, 7), glow(c, 1.3), -1.85 + i * 3.3, 6.25, 0); }
    const caps = [-2.5, 2.5].map((x) => { add(g, Cy(0.6, 0.85, 10, 10), hull, x, 5.5, -3.9); return ring(g, 0.66, 10.5, C.amber, 0.09, 2.2); });
    const gear = add(g, new THREE.TorusGeometry(2, 0.32, 6, 12), hull2, 0, 3, 3.62); add(g, Cy(0.5, 0.5, 0.3, 12), glow(c, 2), 0, 3, 3.7).rotation.x = Math.PI / 2;
    add(g, B(5, 0.35, 0.2), glow(C.amber, 2.4), 0, 0.85, 3.56);
    ticks.push((t) => { gear.rotation.z = t * 0.5; caps.forEach((cap, i) => cap.scale.setScalar(1 + Math.sin(t * 3 + i * 2) * 0.12)); });
    return 11.5;
  },
  spire(g, c, ticks) {
    add(g, Cy(2.4, 3.1, 2, 6), hull2, 0, 1.5, 0); add(g, Cy(0.9, 1.9, 14, 6), windows(c, 1.7), 0, 9.5, 0);
    const rings = [6, 9.8, 13.4].map((y, i) => ring(g, 2.9 - i * 0.6, y, c, 0.08));
    add(g, Cy(0.06, 0.06, 6, 4), hull, 0, 19.5, 0); const tip = add(g, new THREE.SphereGeometry(0.3, 10, 8), glow(C.white, 2.6), 0, 22.6, 0);
    const dish = new THREE.Group(); add(dish, new THREE.ConeGeometry(1.1, 0.7, 16, 1, true), hull2, 2.4, 0, 0).rotation.z = -Math.PI / 2; dish.position.y = 16.6; g.add(dish);
    ticks.push((t) => { rings.forEach((r, i) => { r.position.y = [6, 9.8, 13.4][i] + Math.sin(t * 1.1 + i * 1.3) * 0.35; r.rotation.z = t * (0.4 + i * 0.2); }); tip.visible = (t * 1.2) % 1 < 0.6; dish.rotation.y = t * 0.5; });
    return 23.5;
  },
  reactor(g, c, ticks) {
    for (let i = 0; i < 4; i++) add(g, B(0.9, 3.4, 0.9), hull2, Math.cos(i * Math.PI / 2 + 0.78) * 4, 2.2, Math.sin(i * Math.PI / 2 + 0.78) * 4);
    const torus = add(g, new THREE.TorusGeometry(4, 1.05, 14, 48), hull, 0, 3.8, 0); torus.rotation.x = Math.PI / 2;
    ring(g, 4, 4.87, c, 0.08, 2); ring(g, 5.06, 3.8, c, 0.06); ring(g, 2.94, 3.8, c, 0.06);
    const core = add(g, new THREE.SphereGeometry(1.25, 20, 14), glow(c, 2.4), 0, 3.8, 0);
    const arcs = [0, 1, 2].map((i) => add(g, To(2.3, 0.045), glow(C.white, 1.8), 0, 3.8, 0));
    const lamp = new THREE.PointLight(hex(c), 40, 36, 1.8); lamp.position.y = 4.5; g.add(lamp);
    ticks.push((t) => { core.scale.setScalar(1 + Math.sin(t * 3.2) * 0.09); arcs.forEach((a, i) => a.rotation.set(t * (0.9 + i * 0.4) + i, t * (0.6 + i * 0.3), i * 1.1)); });
    return 7.6;
  },
  drill(g, c, ticks) {
    const top = new THREE.Vector3(0, 11.5, 0);
    for (const sx of [-1, 1]) for (const sz of [-1, 1]) {
      strut(g, new THREE.Vector3(sx * 2.6, 0.5, sz * 2.6), new THREE.Vector3(sx * 0.5, 11.5, sz * 0.5), 0.26, hull2);
      for (const k of [0.25, 0.5, 0.75]) { const r = 2.6 - 2.1 * k, y = 0.5 + 11 * k; strut(g, new THREE.Vector3(sx * r, y, sz * r), new THREE.Vector3(-sx * r, y, sz * r), 0.12, hull); strut(g, new THREE.Vector3(sx * r, y, sz * r), new THREE.Vector3(sx * r, y, -sz * r), 0.12, hull); }
    }
    add(g, B(1.6, 0.8, 1.6), hull2, 0, top.y + 0.3, 0); add(g, B(1.7, 0.16, 1.7), glow(c, 2), 0, top.y + 0.8, 0);
    const pit = add(g, new THREE.CircleGeometry(1.6, 24), glow(c, 2.2), 0, 0.56, 0); pit.rotation.x = -Math.PI / 2;
    const shaft = add(g, Cy(0.16, 0.16, 9, 6), hull, 0, 6.5, 0); const bit = add(g, new THREE.ConeGeometry(0.95, 2.4, 8), hull2, 0, 1.6, 0); bit.rotation.x = Math.PI;
    const ore = [[3.6, 0, 1.2, 0.8], [4.3, 0, 0.1, 0.55], [3.9, 0, -0.9, 0.65], [4.8, 0, 1, 0.4], [3.2, 0, 0.2, 0.45]].map(([x, , z, r]) => add(g, new THREE.OctahedronGeometry(r), glow(c, 1.6), x, 0.5 + r, z));
    ticks.push((t) => { bit.rotation.y = t * 5; shaft.rotation.y = t * 5; bit.position.y = 1.7 + Math.sin(t * 2) * 0.25; pit.scale.setScalar(1 + Math.sin(t * 6) * 0.05); ore.forEach((o, i) => { o.rotation.y = t * 0.4 + i; }); });
    return 13.5;
  },
  gate(g, c, ticks) {
    torii(g, 7.4, 8.6, C.verm, 0, 0, 0, 0.42);
    const scan = add(g, new THREE.PlaneGeometry(6.6, 8.2), scanMat(c), 0, 4.4, 0);
    for (const s of [-1, 1]) add(g, B(0.7, 0.7, 0.7), glow(C.gold, 2), s * 5, 0.9, 0);
    ticks.push(() => { scan.visible = true; });
    return 10.8;
  },
  dock(g, c, ticks) {
    add(g, Cy(5.2, 5.6, 0.7, 28), hull2, 0, 0.85, 0); ring(g, 3.2, 1.22, c, 0.05); ring(g, 1.2, 1.22, c, 0.05);
    const lights = Array.from({ length: 12 }, (_, i) => add(g, B(0.3, 0.14, 0.3), glow(c, 2.2), Math.cos(i / 12 * 6.283) * 4.7, 1.26, Math.sin(i / 12 * 6.283) * 4.7));
    add(g, B(1, 8.4, 1), hull, -5.4, 4.7, 0); add(g, B(3, 0.3, 0.4), hull2, -4, 8, 0); add(g, B(0.3, 0.3, 0.3), glow(C.amber, 2.4), -2.6, 7.7, 0);
    const ship = new THREE.Group(); g.add(ship);
    const body = add(ship, new THREE.OctahedronGeometry(1), hull2); body.scale.set(0.85, 0.85, 2.8);
    add(ship, B(0.08, 0.08, 4.2), glow(c, 2), 0, 0.5, 0); add(ship, B(2.6, 0.08, 0.9), hull, 0, 0, -1.4); add(ship, B(0.08, 1.2, 0.9), hull, 0, 0.5, -1.6);
    const engine = add(ship, new THREE.SphereGeometry(0.42, 10, 8), glow(c, 2.8), 0, 0, -2.5);
    const tail = add(ship, new THREE.ConeGeometry(0.4, 4, 10, 1, true), holo(c, 0.35), 0, 0, -4.6); tail.rotation.x = -Math.PI / 2;
    ticks.push((t) => { ship.position.set(0, 5.2 + Math.sin(t * 0.9) * 0.5, 0); ship.rotation.set(Math.sin(t * 0.7) * 0.06 - 0.25, t * 0.15, Math.sin(t * 0.5) * 0.08); engine.scale.setScalar(1 + Math.sin(t * 14) * 0.15); tail.scale.y = 1 + Math.sin(t * 9) * 0.2; lights.forEach((l, i) => { l.visible = ((t * 6 | 0) + i) % 4 !== 0; }); });
    return 9.6;
  },
  cradle(g, c, ticks) {
    add(g, B(8.4, 0.8, 5.2), hull2, 0, 0.9, 0); trim(g, 8.4, 5.2, 1.32, c);
    for (const z of [-1.7, 0, 1.7]) { const r = add(g, To(3.1, 0.2, Math.PI, 24), hull, 0, 1.3, z); add(g, B(0.4, 0.4, 0.4), glow(c, 2), 3.1, 1.5, z); add(g, B(0.4, 0.4, 0.4), glow(c, 2), -3.1, 1.5, z); r.castShadow = true; }
    const ghost = wire(new THREE.OctahedronGeometry(1), c); ghost.scale.set(0.9, 0.9, 2.6); ghost.rotation.y = Math.PI / 2; ghost.position.y = 2.9; g.add(ghost);
    const half = add(g, new THREE.OctahedronGeometry(1), hull2, -0.9, 2.9, 0); half.scale.set(1.3, 0.85, 0.85);
    const spark = add(g, new THREE.SphereGeometry(0.16, 8, 6), glow(C.white, 3), 0, 2.9, 0);
    const lamp = new THREE.PointLight(hex(C.white), 0, 14, 2); g.add(lamp);
    ticks.push((t) => { const k = (t * 0.35) % 1; spark.position.set(-2.4 + k * 4.8, 2.9 + Math.sin(k * 20) * 0.5, Math.cos(k * 20) * 0.6); spark.visible = Math.sin(t * 40) > -0.3; lamp.position.copy(spark.position); lamp.intensity = spark.visible ? 14 : 0; });
    return 6.4;
  },
  archive(g, c, ticks) {
    let y = 0.5;
    for (let i = 0; i < 5; i++) { const w = 7.4 - i * 0.7, d = 5.4 - i * 0.4, x = (i % 2 ? 0.5 : -0.5) * (i < 4 ? 1 : 0); tower(g, w, 1.25, d, i % 2 ? hull2 : windows(c, 1.1), x, y, 0, 3.6); y += 1.25; add(g, B(w - 0.3, 0.09, d + 0.04), glow(c, 1.8), x, y + 0.045, 0); y += 0.09; }
    const sphere = wire(new THREE.IcosahedronGeometry(1.6, 1), c, 0.8); sphere.position.y = y + 2.6; g.add(sphere);
    const core = add(g, new THREE.IcosahedronGeometry(0.5, 0), glow(c, 2.4), 0, y + 2.6, 0);
    ticks.push((t) => { sphere.rotation.set(t * 0.2, t * 0.35, 0); core.rotation.y = -t; sphere.position.y = core.position.y = y + 2.6 + Math.sin(t) * 0.25; });
    return y + 5;
  },
  carillon(g, c, ticks) {
    tower(g, 3, 11, 3, windows(c), 0, 0.5, 0); trim(g, 3.1, 3.1, 11.5, c);
    for (const sx of [-1, 1]) for (const sz of [-1, 1]) add(g, B(0.34, 3, 0.34), hull2, sx * 1.3, 13, sz * 1.3);
    const roof = add(g, new THREE.ConeGeometry(2.7, 2.2, 4), hull2, 0, 15.6, 0); roof.rotation.y = Math.PI / 4; add(g, Cy(0.05, 0.05, 2.2, 4), glow(c), 0, 17.8, 0);
    const bell = add(g, new THREE.SphereGeometry(0.95, 16, 12), glow(c, 2.2), 0, 13, 0);
    const waves = [0, 1, 2].map(() => { const m = add(g, To(1, 0.05), holo(c, 0.6), 0, 13, 0); m.rotation.x = Math.PI / 2; return m; });
    ticks.push((t) => { bell.rotation.z = Math.sin(t * 2.2) * 0.35; bell.scale.setScalar(1 + Math.max(0, Math.sin(t * 2.2)) * 0.08); waves.forEach((w, i) => { const k = (t * 0.33 + i / 3) % 1; w.scale.setScalar(1 + k * 8); w.material.opacity = 0.55 * (1 - k); }); });
    return 19;
  },
  beacon(g, c, ticks) {
    add(g, Cy(1.6, 2.2, 1.2, 8), hull2, 0, 1.1, 0); add(g, Cy(0.28, 0.6, 13, 8), hull, 0, 8, 0);
    for (const y of [5, 9, 12.5]) add(g, B(2.6 - y * 0.1, 0.14, 0.14), hull2, 0, y, 0);
    const screen = add(g, new THREE.PlaneGeometry(7.4, 4.2), barsMat(C.cyan), 0, 6.6, 1.2); screen.rotation.x = -0.12;
    const lamp = add(g, new THREE.SphereGeometry(0.36, 10, 8), glow(c, 2.8), 0, 14.8, 0);
    const sweep = new THREE.Group(); sweep.position.y = 14.8; g.add(sweep);
    const cone = add(sweep, new THREE.ConeGeometry(3, 22, 24, 1, true), holo(c, 0.07), 0, 0, 0); cone.geometry.translate(0, -11, 0); cone.rotation.z = Math.PI / 2 + 0.35;
    ticks.push((t) => { sweep.rotation.y = t * 0.5; lamp.scale.setScalar(1 + Math.sin(t * 5) * 0.2); });
    return 16.5;
  },
  vault(g, c, ticks) {
    add(g, Cy(5, 5.6, 4, 8), dark, 0, 2.5, 0); add(g, Cy(3.6, 5, 1.1, 8), hull, 0, 5.05, 0); ring(g, 3.62, 5.62, c, 0.07, 1.8);
    for (let i = 0; i < 8; i++) { const a = i / 8 * 6.283 + 0.39; add(g, B(0.12, 3.6, 0.12), glow(c, 1.4), Math.cos(a) * 5.36, 2.5, Math.sin(a) * 5.36); }
    const door = new THREE.Group(); door.position.set(0, 2.5, 4.95); g.add(door);
    add(door, Cy(2.1, 2.1, 0.5, 28), hull2).rotation.x = Math.PI / 2;
    const lock = add(door, To(1.55, 0.09), glow(c, 2.2), 0, 0, 0.3); const bolts = new THREE.Group(); door.add(bolts); bolts.position.z = 0.3;
    for (let i = 0; i < 3; i++) add(bolts, B(0.9, 0.2, 0.12), glow(C.white, 1.6), Math.cos(i * 2.094) * 0.75, Math.sin(i * 2.094) * 0.75, 0).rotation.z = i * 2.094;
    ticks.push((t) => { lock.rotation.z = t * 0.25; bolts.rotation.z = -t * 0.6; });
    return 7.2;
  },
  hangar(g, c, ticks) {
    add(g, B(11, 0.5, 9), dark, 0, 0.75, 0); trim(g, 11, 9, 1.02, c);
    for (let i = 0; i < 5; i++) { const r = add(g, To(4.3, 0.24, Math.PI, 24), hull2, -4.4 + i * 2.2, 1, 0); r.rotation.y = Math.PI / 2; }
    const pods = [];
    for (let i = 0; i < 4; i++) for (const z of [-1.6, 1.6]) { add(g, B(1.3, 0.9, 1.8), hull, -3.3 + i * 2.2, 1.45, z); pods.push(add(g, B(0.9, 0.08, 0.2), glow(c, 2.2), -3.3 + i * 2.2, 1.95, z + 0.95 * Math.sign(z))); }
    ticks.push((t) => pods.forEach((p, i) => { p.visible = Math.sin(t * 2 + i * 0.9) > -0.6; }));
    return 6.4;
  },
  workshop(g, c, ticks) {
    tower(g, 6, 3, 5, windows(C.amber, 1.1), 0, 0.5, 0); trim(g, 6.1, 5.1, 3.52, c);
    for (const z of [-1.4, 1.4]) { const p = add(g, Cy(0.26, 0.26, 6.6, 10), hull2, 0, 4, z); p.rotation.z = Math.PI / 2; for (const x of [-2, 0, 2]) { const b = add(g, To(0.3, 0.05), glow(c, 1.8), x, 4, z); b.rotation.y = Math.PI / 2; } }
    add(g, Cy(1.1, 1.1, 0.5, 20), hull, 0, 3.8, 0); const fan = new THREE.Group(); fan.position.y = 4.12; g.add(fan);
    add(fan, B(2, 0.06, 0.34), hull2); add(fan, B(0.34, 0.06, 2), hull2);
    add(g, B(0.2, 2, 3), hull, 3.3, 1.5, 0); for (const z of [-1, 0, 1]) add(g, B(0.1, 0.5, 0.5), glow(C.amber, 2), 3.45, 1.9, z);
    ticks.push((t) => { fan.rotation.y = t * 7; });
    return 5.6;
  },
  observatory(g, c, ticks) {
    add(g, Cy(4, 4.4, 2.4, 28), hull2, 0, 1.7, 0); ring(g, 4.05, 2.92, c);
    add(g, new THREE.SphereGeometry(3.8, 28, 14, 0, Math.PI * 2, 0, Math.PI / 2), hull, 0, 2.9, 0);
    const slit = add(g, B(0.5, 3.6, 0.2), glow(c, 2), 0, 5, 3); slit.rotation.x = -0.75;
    const globe = add(g, new THREE.SphereGeometry(0.9, 20, 14), glow(C.jade, 1.5), 0, 10, 0);
    const meridian = wire(new THREE.IcosahedronGeometry(0.93, 1), C.cyan, 0.7); meridian.position.y = 10; g.add(meridian);
    const rings = [2.9, 2.4, 1.9].map((r, i) => add(g, To(r, 0.05), glow(i === 1 ? C.gold : c, 1.9), 0, 10, 0));
    const moon = add(g, new THREE.SphereGeometry(0.2, 8, 6), glow(C.white, 2.4));
    ticks.push((t) => { rings[0].rotation.set(t * 0.3, t * 0.2, 0); rings[1].rotation.set(Math.PI / 2 + t * 0.25, 0, t * 0.4); rings[2].rotation.set(0.6, t * 0.5, t * 0.3); globe.rotation.y = meridian.rotation.y = t * 0.3; moon.position.set(Math.cos(t * 0.8) * 2.4, 10 + Math.sin(t * 0.8) * 0.6, Math.sin(t * 0.8) * 2.4); });
    return 13.4;
  },
  outpost(g, c, ticks) {
    add(g, B(1.8, 1.3, 1.8), hull2, 0.9, 1.15, 0.4); add(g, Cy(0.12, 0.3, 7.5, 6), hull, -0.4, 4.2, 0);
    const r = ring(g, 1.25, 6, c, 0.05); r.position.x = -0.4; const tip = add(g, new THREE.SphereGeometry(0.22, 8, 6), glow(c, 2.6), -0.4, 8.1, 0);
    ticks.push((t) => { r.rotation.z = t * 0.6; r.position.y = 6 + Math.sin(t) * 0.3; tip.visible = (t * 0.8) % 1 < 0.5; });
    return 9;
  },
};

const RADIUS = { sanctum: 12.5, loom: 6.5, refinery: 6, biodome: 6.4, forge: 6.6, foundry: 7.6, spire: 4.6, reactor: 6.8, drill: 6, gate: 6.4, dock: 7, cradle: 6.6, archive: 6, carillon: 4.4, beacon: 5.4, vault: 6.8, hangar: 7.6, workshop: 5.6, observatory: 5.8, outpost: 3 };

export function build(form, color) {
  const group = new THREE.Group(); const ticks = [];
  const radius = RADIUS[form] || 6;
  if (form !== 'outpost') pad(group, radius, color);
  const top = (FORMS[form] || FORMS.outpost)(group, color, ticks);
  return { group, top, radius, tick: (t, dt) => { for (const f of ticks) f(t, dt); } };
}

// A memory: a shard planted beside its building.
export function shard(color) {
  const g = new THREE.Group();
  const m = new THREE.Mesh(new THREE.OctahedronGeometry(0.42), glow(color, 1.9)); m.scale.y = 2; m.position.y = 1.5; g.add(m);
  const base = new THREE.Mesh(Cy(0.3, 0.42, 0.3, 6), dark); base.position.y = 0.65; g.add(base);
  return { group: g, tick: (t, i) => { m.rotation.y = t * 0.8 + i; m.position.y = 1.6 + Math.sin(t * 1.5 + i * 2) * 0.14; } };
}

// A skill: a stele with a lit glyph face.
export function stele(color, glyph) {
  const g = new THREE.Group();
  const cv = document.createElement('canvas'); cv.width = 64; cv.height = 128; const x = cv.getContext('2d');
  x.fillStyle = '#000'; x.fillRect(0, 0, 64, 128); x.strokeStyle = x.fillStyle = '#fff'; x.lineWidth = 3; x.strokeRect(8, 8, 48, 112);
  x.font = '700 44px "Avenir Next Condensed", "DIN Condensed", sans-serif'; x.textAlign = 'center'; x.textBaseline = 'middle'; x.fillText(glyph, 32, 50);
  for (let i = 0; i < 4; i++) x.fillRect(16, 84 + i * 8, 14 + ((glyph.charCodeAt(0) * (i + 3)) % 18), 3);
  const tex = new THREE.CanvasTexture(cv);
  const face = new THREE.MeshStandardMaterial({ color: 0x0c101c, metalness: 0.6, roughness: 0.5, emissive: hex(color), emissiveMap: tex, emissiveIntensity: 2.2 });
  const slab = new THREE.Mesh(B(1.5, 3.4, 0.5), [hull, hull, hull, hull, face, face]); slab.position.y = 2.2; slab.castShadow = true; g.add(slab);
  const foot = new THREE.Mesh(B(2, 0.5, 1), dark); foot.position.y = 0.25; g.add(foot);
  const cap = new THREE.Mesh(B(1.6, 0.1, 0.6), glow(color, 2)); cap.position.y = 3.95; g.add(cap);
  return { group: g };
}
