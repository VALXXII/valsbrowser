#pragma once
// Passkeys: Browser does not offer a passkey under a user-name field (WebAuthn « conditional mediation »).
//
// Why: picking the passkey the engine suggests under the field ends, on Google among others, in Windows'
// « Un problème s'est produit lors de la connexion avec votre clé d'accès ». Both causes are upstream and cannot be
// fixed here: MicrosoftEdge/WebView2Feedback #5740 (engine) and a Windows Hello PRF defect (0x8009000B). The same
// sites' own « Sign in with a passkey » button (a modal request) works. So every page sees a browser that does not
// support passkey autofill, and shows its button instead (owner's decision, 2026-12-15).
//
// Injected with AddScriptToExecuteOnDocumentCreated (main.cpp, next to the scrollbar and print scripts): every
// document and frame, main world, before any page script. What the page sees:
//  * PublicKeyCredential.isConditionalMediationAvailable() resolves false;
//  * PublicKeyCredential.getClientCapabilities() reports conditionalGet: false and conditionalCreate: false, every
//    other capability as the engine gives it;
//  * navigator.credentials.get({mediation: 'conditional', publicKey}) never reaches the engine: no Windows prompt,
//    nothing under the field. Its promise stays pending until its AbortSignal aborts, then rejects with the signal's
//    reason, which is what an engine that supports it does while the user picks nothing. A page that skips feature
//    detection keeps a working form, and the usual « abort the conditional request, then start the modal one »
//    sequence sees the AbortError it expects (an immediate rejection could send some pages into a retry loop or
//    show an error message next to the form);
//  * everything else goes to the engine untouched: a modal get, create, passwords, federated credentials,
//    mediation 'optional' / 'required' / 'silent', a conditional request without publicKey, a call on something
//    that is not navigator.credentials, and a signal that is not an AbortSignal (their native TypeError).
// Limit: a frame whose document is never navigated (about:blank written by its parent) gets no document script; the
// big sites do not ask for a passkey from one.
// The replacements keep the native names, lengths and property flags, are not constructors, and leave no global.
// No setting and no UI: this is a correction, not a feature. Test: tests/passkey-autofill/run.py.

namespace NativeChrome { namespace Passkey {

inline constexpr wchar_t NoAutofillScript[] = LR"JS((()=>{'use strict';try{
const W=window,PKC=W.PublicKeyCredential;if(typeof PKC!=='function')return;
const O=Object,define=O.defineProperty,describe=O.getOwnPropertyDescriptor,apply=Reflect.apply,P=W.Promise,then=P.prototype.then;
const swap=(owner,key,make)=>{const d=owner&&describe(owner,key);if(!d||typeof d.value!=='function')return;
  define(owner,key,{value:make(d.value),writable:d.writable,enumerable:d.enumerable,configurable:d.configurable});};
swap(PKC,'isConditionalMediationAvailable',()=>({isConditionalMediationAvailable(){return P.resolve(false);}}).isConditionalMediationAvailable);
swap(PKC,'getClientCapabilities',real=>({getClientCapabilities(){
  return apply(then,apply(real,this,arguments),[r=>{if(r&&typeof r==='object'){r.conditionalGet=false;r.conditionalCreate=false;}return r;}]);
}}).getClientCapabilities);
const CC=W.CredentialsContainer,AS=W.AbortSignal,DE=W.DOMException;
const aborted=AS&&describe(AS.prototype,'aborted'),reason=AS&&describe(AS.prototype,'reason');
const listen=W.EventTarget&&EventTarget.prototype.addEventListener;
swap(CC&&CC.prototype,'get',real=>({get(){
  const o=arguments[0];let quiet=false,signal;
  try{quiet=this instanceof CC&&o!==null&&typeof o==='object'&&o.mediation==='conditional'&&o.publicKey!==null&&typeof o.publicKey==='object';
      if(quiet){signal=o.signal;if(signal!==undefined&&signal!==null){if(!aborted)quiet=false;else aborted.get.call(signal);}}}   // not an AbortSignal: the engine's TypeError
  catch(e){quiet=false;}
  if(!quiet)return apply(real,this,arguments);
  return new P((_,reject)=>{if(signal===undefined||signal===null)return;
    const why=()=>{const r=reason?reason.get.call(signal):undefined;return r!==undefined?r:new DE('signal is aborted without reason','AbortError');};
    if(aborted.get.call(signal)){reject(why());return;}
    apply(listen,signal,['abort',()=>reject(why()),{once:true}]);});
}}).get);
}catch(e){}})();)JS";

}}  // namespace NativeChrome::Passkey
