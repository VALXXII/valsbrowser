// tests/passkey-autofill: what a page (or a frame) sees of passkeys. Only local pages, only DevTools' virtual
// authenticator (the host turns it on before the first page loads, so the engine never asks Windows).
'use strict';
const sleep = ms => new Promise(r => setTimeout(r, ms));
const within = (p, ms) => Promise.race([p, sleep(ms).then(() => { throw { name: 'timeout', message: ms + ' ms' }; })]);
const outcome = async f => { try { const v = await within(Promise.resolve().then(f), 10000); return { ok: true, v }; } catch (e) { return { ok: false, e: (e && e.name) + ': ' + (e && e.message) }; } };
const challenge = () => crypto.getRandomValues(new Uint8Array(32));
const RP = location.hostname === 'localhost' ? 'localhost' : undefined;

function shape(owner, key) {
  const d = owner && Object.getOwnPropertyDescriptor(owner, key);
  if (!d) return 'absent';
  const f = d.value;
  let construct = true; try { Reflect.construct(String, [], f); } catch (e) { construct = false; }
  return { type: typeof f, name: f && f.name, length: f && f.length, writable: d.writable, enumerable: d.enumerable, configurable: d.configurable,
           prototype: !!f && Object.prototype.hasOwnProperty.call(f, 'prototype'), construct };
}

// A conditional request (the passkey under the field): its state after 1.5 s, then after its signal aborts.
async function conditional() {
  const ac = new AbortController(), reason = new Error('test-abort'), out = { state: 'pending' };
  let p;
  try {
    p = navigator.credentials.get({ mediation: 'conditional', signal: ac.signal,
      publicKey: { challenge: challenge(), rpId: RP, userVerification: 'preferred', allowCredentials: [] } });
  } catch (e) { return { thrown: e && e.name }; }
  p.then(c => { out.state = 'resolved'; out.id = c && c.id; }, e => { out.state = 'rejected'; out.sameReason = e === reason; out.error = e && (e.name + ': ' + e.message); });
  await sleep(1500);
  const before = out.state;
  ac.abort(reason);
  await sleep(400);
  return { before, after: out.state, sameReason: out.sameReason, error: out.error, id: out.id };
}
async function preAborted() {
  const ac = new AbortController(), reason = new Error('pre-abort'); ac.abort(reason);
  try { await within(navigator.credentials.get({ mediation: 'conditional', signal: ac.signal, publicKey: { challenge: challenge(), rpId: RP } }), 3000); return 'resolved'; }
  catch (e) { return e === reason ? 'rejected with the reason' : 'rejected: ' + (e && e.name); }
}
const modalGet = mediation => outcome(async () => {
  const c = await navigator.credentials.get(Object.assign({ publicKey: { challenge: challenge(), rpId: RP, userVerification: 'preferred' } }, mediation ? { mediation } : {}));
  return c ? c.id : null;
});
const kind = r => r.ok ? 'resolved ' + (r.v === null ? 'null' : typeof r.v) : r.e.split(':')[0];

window.passkeyChecks = async function (where, { create = false, modal = false } = {}) {
  const r = { where };
  const PKC = window.PublicKeyCredential;
  r.pkc = typeof PKC;
  if (typeof PKC !== 'function') return r;
  r.isCMA = typeof PKC.isConditionalMediationAvailable === 'function' ? await outcome(() => PKC.isConditionalMediationAvailable()) : 'absent';
  r.caps = typeof PKC.getClientCapabilities === 'function' ? await outcome(() => PKC.getClientCapabilities()) : 'absent';
  r.shapes = { isConditionalMediationAvailable: shape(PKC, 'isConditionalMediationAvailable'), getClientCapabilities: shape(PKC, 'getClientCapabilities'),
               get: shape(CredentialsContainer.prototype, 'get'), create: shape(CredentialsContainer.prototype, 'create'),
               store: shape(CredentialsContainer.prototype, 'store') };
  r.globals = Object.getOwnPropertyNames(window).sort();
  if (create) {
    r.create = await outcome(async () => {
      const c = await navigator.credentials.create({ publicKey: { challenge: challenge(), rp: { id: 'localhost', name: 'Passkey test' },
        user: { id: new Uint8Array([1, 2, 3, 4]), name: 'test', displayName: 'Test' }, pubKeyCredParams: [{ type: 'public-key', alg: -7 }],
        authenticatorSelection: { residentKey: 'required', userVerification: 'preferred' }, attestation: 'none', timeout: 10000 } });
      return c && c.id;
    });
  }
  r.conditional = await conditional();
  r.preAborted = await preAborted();
  r.illegal = await outcome(() => CredentialsContainer.prototype.get.call({}, { mediation: 'conditional', publicKey: { challenge: challenge() } }));
  r.badSignal = await outcome(() => navigator.credentials.get({ mediation: 'conditional', signal: {}, publicKey: { challenge: challenge() } }));
  if (modal) {
    r.modal = await modalGet();
    r.required = kind(await modalGet('required'));
    r.silent = kind(await modalGet('silent'));
    r.password = kind(await outcome(() => navigator.credentials.get({ password: true })));
  }
  return r;
};
