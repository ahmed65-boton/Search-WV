#include "js_host.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
struct SwvJs;
typedef const char* (*SwvDispatchFn)(void* user, const char* method, uint32_t argc,
                                     const char* const* argv);
struct SwvJsCallbacks {
    void* user;
    SwvDispatchFn dispatch;
};
SwvJs* swv_js_create(SwvJsCallbacks callbacks);
void swv_js_destroy(SwvJs* host);
int swv_js_eval(SwvJs* host, const char* code, size_t len, const char* filename);
const char* swv_js_last_error(SwvJs* host);
}

namespace swv {

namespace {

const char* kShim = R"JS(
(function () {
  'use strict';
  var call = globalThis.__swv_call;
  if (typeof call !== 'function') {
    throw new Error('__swv_call bridge is missing');
  }
  function s(v) { return (v === undefined || v === null) ? '' : String(v); }
  function split(v) {
    if (v === undefined || v === null) return [];
    var str = String(v);
    if (str === '') return [];
    return str.split(',');
  }
  var cache = new Map();
  var evt = new Map();
  var elementIds = [];

  function cssName(p) {
    if (p === 'cssFloat') return 'float';
    if (p === 'background') return 'background';
    return String(p).replace(/[A-Z]/g, function (m) { return '-' + m.toLowerCase(); });
  }

  function Style(el) {
    this.__el = el;
  }
  Style.prototype.getPropertyValue = function (p) {
    return s(call('styleGet', this.__el.__id, String(p)));
  };
  Style.prototype.setProperty = function (p, v) {
    var val = (v === undefined || v === null) ? '' : String(v);
    call('styleSet', this.__el.__id, String(p), val);
  };
  Style.prototype.removeProperty = function (p) {
    call('styleSet', this.__el.__id, String(p), '');
    return '';
  };
  function wrapStyle(el) {
    if (!el.__style) {
      var base = new Style(el);
      el.__style = new Proxy(base, {
        get: function (t, p) {
          if (p in t || typeof p !== 'string') return t[p];
          if (p === 'cssText') return s(call('styleText', el.__id));
          return t.getPropertyValue(cssName(p));
        },
        set: function (t, p, v) {
          if (typeof p === 'string') {
            if (p === 'cssText') { call('styleSetAll', el.__id, s(v)); return true; }
            t.setProperty(cssName(p), v);
            return true;
          }
          return true;
        }
      });
    }
    return el.__style;
  }

  function ClassList(el) {
    this.__el = el;
  }
  ClassList.prototype.add = function () {
    for (var i = 0; i < arguments.length; i++) call('classListAdd', this.__el.__id, String(arguments[i]));
  };
  ClassList.prototype.remove = function () {
    for (var i = 0; i < arguments.length; i++) call('classListRemove', this.__el.__id, String(arguments[i]));
  };
  ClassList.prototype.contains = function (c) {
    return s(call('classListContains', this.__el.__id, String(c))) === '1';
  };
  ClassList.prototype.toggle = function (c, force) {
    var has = this.contains(c);
    var shouldAdd = (force === undefined) ? !has : !!force;
    if (shouldAdd) { if (!has) this.add(c); return true; }
    if (has) this.remove(c);
    return false;
  };
  ClassList.prototype.replace = function (a, b) {
    if (this.contains(a)) { this.remove(a); this.add(b); return true; }
    return false;
  };
  Object.defineProperty(ClassList.prototype, 'value', {
    get: function () { return this.__el.className; }
  });
  Object.defineProperty(ClassList.prototype, 'length', {
    get: function () { return this.__el.className.split(/\s+/).filter(Boolean).length; }
  });

  function Node(id) {
    this.__id = s(id);
  }
  Object.defineProperty(Node.prototype, 'nodeType', {
    get: function () { return parseInt(s(call('nodeType', this.__id)) || '0', 10); }
  });
  Object.defineProperty(Node.prototype, 'nodeName', {
    get: function () { return s(call('nodeName', this.__id)); }
  });
  Object.defineProperty(Node.prototype, 'tagName', {
    get: function () { return s(call('nodeName', this.__id)); }
  });
  Object.defineProperty(Node.prototype, 'id', {
    get: function () { return s(call('attr', this.__id, 'id')); },
    set: function (v) { call('setAttr', this.__id, 'id', s(v)); }
  });
  Object.defineProperty(Node.prototype, 'className', {
    get: function () { return s(call('attr', this.__id, 'class')); },
    set: function (v) { call('setAttr', this.__id, 'class', s(v)); }
  });
  Object.defineProperty(Node.prototype, 'textContent', {
    get: function () { return s(call('text', this.__id)); },
    set: function (v) { call('setText', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'innerText', {
    get: function () { return s(call('text', this.__id)); },
    set: function (v) { call('setText', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'data', {
    get: function () { return s(call('text', this.__id)); },
    set: function (v) { call('setText', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'nodeValue', {
    get: function () { return s(call('text', this.__id)); },
    set: function (v) { call('setText', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'innerHTML', {
    get: function () { return s(call('innerHTML', this.__id)); },
    set: function (v) { call('setInnerHTML', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'outerHTML', {
    get: function () { return s(call('outerHTML', this.__id)); },
    set: function (v) { call('setOuterHTML', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'parentNode', {
    get: function () {
      var p = call('parent', this.__id);
      if (p === undefined || p === null || String(p) === '') return null;
      return wrap(p);
    }
  });
  Object.defineProperty(Node.prototype, 'parentElement', {
    get: function () {
      var p = this.parentNode;
      return (p && p.nodeType === 1) ? p : null;
    }
  });
  Object.defineProperty(Node.prototype, 'children', {
    get: function () { return split(call('children', this.__id)).map(wrap); }
  });
  Object.defineProperty(Node.prototype, 'childNodes', {
    get: function () { return split(call('childNodes', this.__id)).map(wrap); }
  });
  Object.defineProperty(Node.prototype, 'firstChild', {
    get: function () { var c = this.childNodes; return c.length ? c[0] : null; }
  });
  Object.defineProperty(Node.prototype, 'lastChild', {
    get: function () { var c = this.childNodes; return c.length ? c[c.length - 1] : null; }
  });
  Object.defineProperty(Node.prototype, 'firstElementChild', {
    get: function () { var c = this.children; return c.length ? c[0] : null; }
  });
  Object.defineProperty(Node.prototype, 'lastElementChild', {
    get: function () { var c = this.children; return c.length ? c[c.length - 1] : null; }
  });
  Object.defineProperty(Node.prototype, 'nextSibling', {
    get: function () {
      var r = call('sibling', this.__id, '1');
      return (r === undefined || r === null || String(r) === '') ? null : wrap(r);
    }
  });
  Object.defineProperty(Node.prototype, 'previousSibling', {
    get: function () {
      var r = call('sibling', this.__id, '0');
      return (r === undefined || r === null || String(r) === '') ? null : wrap(r);
    }
  });
  Object.defineProperty(Node.prototype, 'nextElementSibling', {
    get: function () {
      var r = call('elementSibling', this.__id, '1');
      return (r === undefined || r === null || String(r) === '') ? null : wrap(r);
    }
  });
  Object.defineProperty(Node.prototype, 'previousElementSibling', {
    get: function () {
      var r = call('elementSibling', this.__id, '0');
      return (r === undefined || r === null || String(r) === '') ? null : wrap(r);
    }
  });
  Object.defineProperty(Node.prototype, 'style', {
    get: function () { return wrapStyle(this); },
    set: function (v) { call('styleSetAll', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'classList', {
    get: function () { return new ClassList(this); }
  });
  Object.defineProperty(Node.prototype, 'value', {
    get: function () { return s(call('value', this.__id)); },
    set: function (v) { call('setValue', this.__id, s(v)); }
  });
  Object.defineProperty(Node.prototype, 'checked', {
    get: function () { return s(call('attr', this.__id, 'checked')) === '1' || s(call('prop', this.__id, 'checked')); },
    set: function (v) { call('setAttr', this.__id, 'checked', v ? '1' : ''); }
  });
  Object.defineProperty(Node.prototype, 'href', {
    get: function () { return s(call('attr', this.__id, 'href')); }
  });

)JS" R"JS(
  Object.defineProperty(Node.prototype, 'src', {
    get: function () { return s(call('attr', this.__id, 'src')); }
  });
  Object.defineProperty(Node.prototype, 'documentElement', {
    get: function () {
      var r = s(call('querySelector', this.__id, 'html'));
      return r ? wrap(r) : null;
    }
  });
  Object.defineProperty(Node.prototype, 'head', {
    get: function () {
      var r = s(call('querySelector', this.__id, 'head'));
      return r ? wrap(r) : null;
    }
  });
  Object.defineProperty(Node.prototype, 'body', {
    get: function () {
      var r = s(call('querySelector', this.__id, 'body'));
      return r ? wrap(r) : null;
    }
  });
  Object.defineProperty(Node.prototype, 'title', {
    get: function () { return s(call('title')); },
    set: function (v) { call('setTitle', s(v)); }
  });
  Object.defineProperty(Node.prototype, 'ownerDocument', {
    get: function () { return document; }
  });

  Node.prototype.appendChild = function (child) {
    child = unwrap(child);
    if (!child) return null;
    var r = call('appendChild', this.__id, child.__id);
    var id = (r === undefined || r === null || String(r) === '') ? child.__id : String(r);
    return wrap(id);
  };
  Node.prototype.insertBefore = function (child, ref) {
    child = unwrap(child);
    if (!child) return null;
    if (!ref) return this.appendChild(child);
    ref = unwrap(ref);
    call('insertBefore', this.__id, child.__id, ref.__id);
    return wrap(child.__id);
  };
  Node.prototype.removeChild = function (child) {
    child = unwrap(child);
    if (!child) return null;
    call('removeChild', this.__id, child.__id);
    return child;
  };
  Node.prototype.replaceChild = function (newChild, oldChild) {
    newChild = unwrap(newChild); oldChild = unwrap(oldChild);
    if (!newChild || !oldChild) return null;
    call('insertBefore', this.__id, newChild.__id, oldChild.__id);
    call('removeChild', this.__id, oldChild.__id);
    return oldChild;
  };
  Node.prototype.remove = function () { call('remove', this.__id); };
  Node.prototype.__nodes = function (args) {
    var out = [];
    for (var i = 0; i < args.length; i++) {
      var a = args[i];
      if (a && a.__id) out.push(a);
      else out.push(wrap(s(call('createTextNode', '1', s(a)))));
    }
    return out;
  };
  Node.prototype.append = function () {
    var list = this.__nodes(arguments);
    for (var i = 0; i < list.length; i++) call('appendChild', this.__id, list[i].__id);
  };
  Node.prototype.prepend = function () {
    var list = this.__nodes(arguments);
    var first = this.firstChild;
    for (var i = 0; i < list.length; i++) {
      if (first) call('insertBefore', this.__id, list[i].__id, first.__id);
      else call('appendChild', this.__id, list[i].__id);
    }
  };
  Node.prototype.replaceChildren = function () {
    var list = this.__nodes(arguments);
    call('setInnerHTML', this.__id, '');
    for (var i = 0; i < list.length; i++) call('appendChild', this.__id, list[i].__id);
  };
  Node.prototype.before = function () {
    var p = this.parentNode;
    if (!p) return;
    var list = this.__nodes(arguments);
    for (var i = 0; i < list.length; i++) call('insertBefore', p.__id, list[i].__id, this.__id);
  };
  Node.prototype.after = function () {
    var p = this.parentNode;
    if (!p) return;
    var ref = this.nextSibling;
    var list = this.__nodes(arguments);
    for (var i = 0; i < list.length; i++) {
      if (ref) call('insertBefore', p.__id, list[i].__id, ref.__id);
      else call('appendChild', p.__id, list[i].__id);
    }
  };
  Node.prototype.replaceWith = function () {
    var p = this.parentNode;
    if (!p) return;
    var ref = this.nextSibling;
    var list = this.__nodes(arguments);
    for (var i = 0; i < list.length; i++) {
      if (ref) call('insertBefore', p.__id, list[i].__id, ref.__id);
      else call('appendChild', p.__id, list[i].__id);
    }
    call('remove', this.__id);
  };
  Node.prototype.insertAdjacentElement = function (pos, el) {
    this.insertAdjacentHTML(pos, '');
    var p = String(pos).toLowerCase();
    if (p === 'beforeend') call('appendChild', this.__id, el.__id);
    else if (p === 'afterbegin') { var f = this.firstChild; if (f) call('insertBefore', this.__id, el.__id, f.__id); else call('appendChild', this.__id, el.__id); }
    else if (p === 'beforebegin' && this.parentNode) call('insertBefore', this.parentNode.__id, el.__id, this.__id);
    else if (p === 'afterend' && this.parentNode) { var n = this.nextSibling; if (n) call('insertBefore', this.parentNode.__id, el.__id, n.__id); else call('appendChild', this.parentNode.__id, el.__id); }
    return el;
  };
  Node.prototype.insertAdjacentText = function (pos, text) {
    var p = String(pos).toLowerCase();
    if (p === 'beforeend' || p === 'afterbegin') {
      var t = wrap(s(call('createTextNode', this.__id, s(text))));
      if (p === 'beforeend') call('appendChild', this.__id, t.__id);
      else { var f = this.firstChild; if (f) call('insertBefore', this.__id, t.__id, f.__id); else call('appendChild', this.__id, t.__id); }
    } else {
      var parent = this.parentNode;
      if (!parent) return;
      var tx = wrap(s(call('createTextNode', parent.__id, s(text))));
      if (p === 'beforebegin') call('insertBefore', parent.__id, tx.__id, this.__id);
      else { var n = this.nextSibling; if (n) call('insertBefore', parent.__id, tx.__id, n.__id); else call('appendChild', parent.__id, tx.__id); }
    }
  };
  Node.prototype.contains = function (other) {
    other = unwrap(other);
    return other ? s(call('contains', this.__id, other.__id)) === '1' : false;
  };
  Node.prototype.getAttribute = function (n) {
    var v = call('attr', this.__id, s(n));
    return (v === undefined || v === null) ? null : String(v);
  };
  Node.prototype.hasAttribute = function (n) {
    return s(call('hasAttr', this.__id, s(n))) === '1';
  };
  Node.prototype.setAttribute = function (n, v) { call('setAttr', this.__id, s(n), s(v)); };
  Node.prototype.removeAttribute = function (n) { call('removeAttr', this.__id, s(n)); };
  Node.prototype.getAttributeNames = function () { return split(call('attrNames', this.__id)); };
  Node.prototype.querySelector = function (sel) {
    var r = s(call('querySelector', this.__id, s(sel)));
    return r ? wrap(r) : null;
  };
  Node.prototype.querySelectorAll = function (sel) {
    return split(call('querySelectorAll', this.__id, s(sel))).map(wrap);
  };
  Node.prototype.getElementsByTagName = function (t) {
    return split(call('getElementsByTagName', this.__id, s(t))).map(wrap);
  };
  Node.prototype.getElementsByClassName = function (c) {
    return split(call('getElementsByClassName', this.__id, s(c))).map(wrap);
  };
  Node.prototype.getElementsByName = function (n) {
    return split(call('getElementsByName', this.__id, s(n))).map(wrap);
  };
  Node.prototype.getElementById = function (id) {
    var r = call('getById', this.__id, s(id));
    return (r === undefined || r === null || String(r) === '') ? null : wrap(r);
  };
  Node.prototype.write = function () {
    var html = '';
    for (var i = 0; i < arguments.length; i++) html += s(arguments[i]);
    call('write', html);
  };
  Node.prototype.writeln = function () {
    var html = '';
    for (var i = 0; i < arguments.length; i++) html += s(arguments[i]);
    call('write', html + '\n');
  };
  Node.prototype.closest = function (sel) {
    var cur = this;
    while (cur && cur.nodeType === 1) {
      if (cur.matches(sel)) return cur;
      cur = cur.parentElement;
    }
    return null;
  };
  Node.prototype.matches = function (sel) {
    var cur = this;
    var p = cur.parentNode;
    if (!p) return false;
    var list = p.querySelectorAll(sel);
    for (var i = 0; i < list.length; i++) if (list[i].__id === cur.__id) return true;
    return false;
  };
  Node.prototype.createTextNode = function (t) {
    return wrap(s(call('createTextNode', this.__id, s(t))));
  };
  Node.prototype.createComment = function (t) {
    return wrap(s(call('createComment', this.__id, s(t))));
  };
  Node.prototype.createElement = function (t) {
    return wrap(s(call('createElement', this.__id, s(t))));
  };
  Node.prototype.addEventListener = function (type, fn, opts) {
    if (typeof fn !== 'function') return;
    var id = this.__id;
    if (!evt.has(id)) evt.set(id, {});
    var map = evt.get(id);
    if (!map[type]) map[type] = [];
    if (map[type].indexOf(fn) === -1) map[type].push(fn);
  };
  Node.prototype.removeEventListener = function (type, fn) {
    var map = evt.get(this.__id);
    if (!map || !map[type]) return;
    var i = map[type].indexOf(fn);
    if (i !== -1) map[type].splice(i, 1);
  };
  Node.prototype.dispatchEvent = function (event) {
    if (!event || !event.type) return true;
    if (!event.target) event.target = this;
    event.currentTarget = this;
    if (event.defaultPrevented === undefined) event.defaultPrevented = false;
    if (typeof event.preventDefault !== 'function') {
      event.preventDefault = function () { this.defaultPrevented = true; };
    }
    if (typeof event.stopPropagation !== 'function') {
      event.stopPropagation = function () { this._stopped = true; };
    }
    var map = evt.get(this.__id);
    var handler = this['on' + event.type];
    if (typeof handler === 'function') {
      try { handler.call(this, event); } catch (e) { console.error(e); }
    }
    if (map && map[event.type]) {
      var list = map[event.type].slice();
      for (var i = 0; i < list.length; i++) {
        try { list[i].call(this, event); } catch (e) { console.error(e); }
      }
    }
    if (event.bubbles && !event._stopped && this.parentNode) {
      this.parentNode.dispatchEvent(event);
    }
    return !event.defaultPrevented;
  };
  Node.prototype.insertAdjacentHTML = function (pos, html) {
    var p = String(pos).toLowerCase();
    html = s(html);
    if (p === 'beforeend') { call('setInnerHTML', this.__id, s(call('innerHTML', this.__id)) + html); return; }
    if (p === 'afterbegin') { call('setInnerHTML', this.__id, html + s(call('innerHTML', this.__id))); return; }
    var parent = this.parentNode;
    if (!parent) return;
    var tmp = document.createElement('div');
    call('setInnerHTML', tmp.__id, html);
    var kids = split(call('childNodes', tmp.__id)).map(wrap);
    if (p === 'beforebegin') {
      for (var i = 0; i < kids.length; i++) parent.insertBefore(kids[i], this);
    } else if (p === 'afterend') {
      var next = this.nextSibling;
      for (var i = 0; i < kids.length; i++) parent.insertBefore(kids[i], next);
    }
  };
  Node.prototype.click = function () {
    this.dispatchEvent({
      type: 'click', target: this, bubbles: true, cancelable: true, defaultPrevented: false,
      preventDefault: function () { this.defaultPrevented = true; },
      stopPropagation: function () { this._stopped = true; }
    });
  };
  Node.prototype.focus = function () {};
  Node.prototype.blur = function () {};
  Node.prototype.scrollIntoView = function () {};

  function unwrap(node) {
    if (!node) return null;
    if (node instanceof Node) return node;
    if (typeof node === 'string') return wrap(s(call('createTextNode', '1', node)));
    return null;
  }

  function wrap(id) {
    if (id === undefined || id === null) return null;
    var k = String(id);
    if (k === '') return null;
    var existing = cache.get(k);
    if (existing) return existing;
    var n = new Node(k);
    cache.set(k, n);
    return n;
  }

  var document = wrap('1');
  globalThis.document = document;
  globalThis.Node = Node;
  globalThis.Element = Node;
  globalThis.HTMLElement = Node;

  var timers = [];
  var timerSeq = 1;
  globalThis.setTimeout = function (fn, ms) {
    var id = timerSeq++;
    if (typeof fn === 'function') timers.push(fn);
    else if (typeof fn === 'string') timers.push(function () { (0, eval)(fn); });
    return id;
  };
  globalThis.clearTimeout = function () {};
  globalThis.setInterval = function (fn, ms) { return globalThis.setTimeout(fn, ms); };
  globalThis.clearInterval = function () {};
  globalThis.requestAnimationFrame = function (fn) { return globalThis.setTimeout(fn, 16); };
  globalThis.cancelAnimationFrame = function () {};
  globalThis.__swv_run_timers = function () {
    var guard = 0;
    while (timers.length && guard++ < 1000) {
      var fn = timers.shift();
      try { fn(); } catch (e) { console.error(e); }
    }
  };
  globalThis.queueMicrotask = function (fn) { timers.push(fn); };

  function stringifyArg(a) {
    if (typeof a === 'string') return a;
    if (a === undefined) return 'undefined';
    if (a === null) return 'null';
    if (typeof a === 'object') {
      try {

)JS" R"JS(
        if (a instanceof Node) return '<' + (a.tagName || 'node').toLowerCase() + '>';
        if (typeof a.stack === 'string' && typeof a.message === 'string') return String(a);
        var j = JSON.stringify(a);
        if (j !== undefined) return j;
      } catch (e) {}
      return String(a);
    }
    return String(a);
  }
  function logArgs(level, args) {
    var parts = [];
    for (var i = 0; i < args.length; i++) parts.push(stringifyArg(args[i]));
    call('console', level, parts.join(' '));
  }
  globalThis.console = {
    log: function () { logArgs('log', arguments); },
    info: function () { logArgs('info', arguments); },
    warn: function () { logArgs('warn', arguments); },
    error: function () { logArgs('error', arguments); },
    debug: function () { logArgs('debug', arguments); },
    trace: function () { logArgs('trace', arguments); },
    dir: function (o) { logArgs('log', [o]); },
    assert: function (cond) {
      if (!cond) {
        var rest = Array.prototype.slice.call(arguments, 1);
        logArgs('error', ['Assertion failed'].concat(rest));
      }
    }
  };
  globalThis.alert = function (msg) { call('console', 'alert', s(msg)); };
  globalThis.print = function () { logArgs('log', arguments); };

  var location = {
    get href() { return s(call('url')); },
    set href(v) { call('navigate', s(v)); },
    get protocol() { var h = s(call('url')); var i = h.indexOf(':'); return i >= 0 ? h.slice(0, i + 1) : ''; },
    get host() {
      var h = s(call('url')); var m = h.match(/^[a-zA-Z]+:\/\/([^\/?#]+)/);
      return m ? m[1] : '';
    },
    get hostname() { return location.host.replace(/:\d+$/, ''); },
    get port() { var m = location.host.match(/:(\d+)$/); return m ? m[1] : ''; },
    get pathname() {
      var h = s(call('url')); var m = h.match(/^[a-zA-Z]+:\/\/[^\/?#]*([^?#]*)/);
      if (m) return m[1] || '/';
      var q = h.indexOf('?'); return q >= 0 ? h.slice(0, q) : h;
    },
    get search() { var h = s(call('url')); var i = h.indexOf('?'); return i >= 0 ? h.slice(i) : ''; },
    get hash() { var h = s(call('url')); var i = h.indexOf('#'); return i >= 0 ? h.slice(i) : ''; },
    get origin() { return location.protocol + '//' + location.host; },
    assign: function (v) { call('navigate', s(v)); },
    replace: function (v) { call('navigate', s(v)); },
    reload: function () { call('reload'); },
    toString: function () { return s(call('url')); }
  };
  globalThis.location = location;
  Object.defineProperty(Node.prototype, 'location', { get: function () { return location; } });
  Object.defineProperty(document, 'URL', { get: function () { return s(call('url')); } });
  Object.defineProperty(document, 'documentURI', { get: function () { return s(call('url')); } });
  Object.defineProperty(document, 'readyState', { get: function () { return 'complete'; } });
  Object.defineProperty(document, 'characterSet', { get: function () { return 'UTF-8'; } });
  Object.defineProperty(document, 'charset', { get: function () { return 'UTF-8'; } });
  Object.defineProperty(document, 'compatMode', { get: function () { return 'CSS1Compat'; } });

  globalThis.window = globalThis;
  globalThis.self = globalThis;
  globalThis.top = globalThis;
  globalThis.parent = globalThis;
  globalThis.frames = globalThis;
  Object.defineProperty(globalThis, 'innerWidth', { get: function () { return parseInt(s(call('viewportWidth')) || '0', 10); } });
  Object.defineProperty(globalThis, 'innerHeight', { get: function () { return parseInt(s(call('viewportHeight')) || '0', 10); } });
  Object.defineProperty(globalThis, 'outerWidth', { get: function () { return globalThis.innerWidth; } });
  Object.defineProperty(globalThis, 'outerHeight', { get: function () { return globalThis.innerHeight; } });
  globalThis.scrollX = 0;
  globalThis.scrollY = 0;
  globalThis.pageXOffset = 0;
  globalThis.pageYOffset = 0;
  globalThis.devicePixelRatio = 1;
  globalThis.navigator = {
    userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) SearchWVEngine/0.1',
    appName: 'Netscape', appVersion: '5.0 (Windows)', platform: 'Win32',
    language: 'en-US', languages: ['en-US'], onLine: true, cookieEnabled: false,
    hardwareConcurrency: 4, maxTouchPoints: 0, vendor: ''
  };
  globalThis.getComputedStyle = function (el) {
    el = unwrap(el);
    var base = new Style(el || document);
    return new Proxy(base, {
      get: function (t, p) {
        if (p in t || typeof p !== 'string') return t[p];
        return s(call('computedStyle', el ? el.__id : '1', cssName(p)));
      },
      set: function () { return true; }
    });
  };
  globalThis.scrollTo = function () {};
  globalThis.scrollBy = function () {};
  var winListeners = {};
  globalThis.addEventListener = function (type, fn) {
    if (typeof fn !== 'function') return;
    if (!winListeners[type]) winListeners[type] = [];
    if (winListeners[type].indexOf(fn) === -1) winListeners[type].push(fn);
  };
  globalThis.removeEventListener = function (type, fn) {
    var list = winListeners[type];
    if (!list) return;
    var i = list.indexOf(fn);
    if (i !== -1) list.splice(i, 1);
  };
  globalThis.dispatchEvent = function (event) {
    if (!event || !event.type) return true;
    globalThis.__swv_fire_window(event.type, event);
    return true;
  };
  globalThis.__swv_fire_window = function (type, event) {
    if (!event) event = { type: type, target: globalThis, preventDefault: function () {}, stopPropagation: function () {} };
    var handler = globalThis['on' + type];
    if (typeof handler === 'function') {
      try { handler.call(globalThis, event); } catch (e) { console.error(e); }
    }
    var list = (winListeners[type] || []).slice();
    for (var i = 0; i < list.length; i++) {
      try { list[i].call(globalThis, event); } catch (e) { console.error(e); }
    }
  };
  globalThis.__swv_click_at = function (id, x, y) {
    var el = wrap(s(id));
    if (!el) { call('clickPrevented', '0'); return; }
    var e = {
      type: 'click', target: el, currentTarget: el, bubbles: true, cancelable: true, defaultPrevented: false,
      clientX: x, clientY: y, pageX: x, pageY: y, button: 0,
      preventDefault: function () { this.defaultPrevented = true; },
      stopPropagation: function () { this._stopped = true; }
    };
    el.dispatchEvent(e);
    call('clickPrevented', e.defaultPrevented ? '1' : '0');
  };
})();

)JS";

const char* kRunTimers = "if (typeof __swv_run_timers === 'function') __swv_run_timers();";

} // namespace

const char* js_shim_source() { return kShim; }

struct JsHost::Impl {
    SwvJs* host = nullptr;
    DispatchFn dispatch;
    std::string result_buffer;

    static const char* trampoline(void* user, const char* method, uint32_t argc, const char* const* argv) {
        auto* self = static_cast<Impl*>(user);
        if (!self || !self->dispatch || !method) return nullptr;
        std::vector<std::string> args;
        args.reserve(argc);
        for (uint32_t i = 0; i < argc; ++i) {
            args.emplace_back(argv && argv[i] ? argv[i] : "");
        }
        std::string out;
        std::string m(method);
        bool defined = self->dispatch(m, args, &out);
        if (!defined) return nullptr;
        self->result_buffer = out;
        return self->result_buffer.c_str();
    }
};

JsHost::JsHost() : impl_(std::make_unique<Impl>()) {}
JsHost::~JsHost() { shutdown(); }

bool JsHost::init(DispatchFn dispatch) {
    shutdown();
    impl_->dispatch = std::move(dispatch);
    SwvJsCallbacks cb{};
    cb.user = impl_.get();
    cb.dispatch = &Impl::trampoline;
    impl_->host = swv_js_create(cb);
    return impl_->host != nullptr;
}

void JsHost::shutdown() {
    if (impl_ && impl_->host) {
        swv_js_destroy(impl_->host);
        impl_->host = nullptr;
    }
}

bool JsHost::available() const { return impl_ && impl_->host != nullptr; }

bool JsHost::eval(const std::string& code, const std::string& filename, std::string* error) {
    if (!available()) {
        if (error) *error = "JavaScript host is not initialized";
        return false;
    }
    int rc = swv_js_eval(impl_->host, code.data(), code.size(), filename.c_str());
    if (rc == 0) return true;
    if (error) {
        const char* msg = swv_js_last_error(impl_->host);
        *error = msg ? msg : "JavaScript error";
    }
    return false;
}

std::string JsHost::eval_to_string(const std::string& code, const std::string& filename, std::string* error) {
    // Wrap in an expression assignment so the result can be read back via a bridge call.
    std::string wrapped = "globalThis.__swv_last_value = (function(){ return (" + code + "); })();";
    // Not used by the engine directly; kept for tooling.
    if (error) error->clear();
    return eval(wrapped, filename, error) ? std::string() : std::string();
}

} // namespace swv
