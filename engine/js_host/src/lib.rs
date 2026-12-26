#![allow(
    non_upper_case_globals,
    non_camel_case_types,
    non_snake_case,
    improper_ctypes
)]

//! C ABI wrapper around SpiderMonkey (via the `mozjs` crate) for the Search WV engine.

use std::cell::RefCell;
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_void};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::ptr;
use std::ptr::NonNull;
use std::sync::Mutex;

use mozjs::context::{JSContext, RawJSContext};
use mozjs::conversions::jsstr_to_string;
use mozjs::jsapi::{AddRawValueRoot, CallArgs, OnNewGlobalHookOption, RemoveRawValueRoot, Value};
use mozjs::jsval::{ObjectValue, StringValue, UndefinedValue};
use mozjs::realm::AutoRealm;
use mozjs::rooted;
use mozjs::rust::wrappers2::{
    JS_ClearPendingException, JS_DefineFunction, JS_GetPendingException, JS_NewGlobalObject,
    JS_NewStringCopyZ, ReportErrorASCII,
};
use mozjs::rust::{
    evaluate_script, CompileOptionsWrapper, Handle, JSEngine, JSEngineHandle, RealmOptions, Runtime,
    SIMPLE_GLOBAL_CLASS,
};

pub type SwvDispatch = Option<
    unsafe extern "C" fn(
        user: *mut c_void,
        method: *const c_char,
        argc: u32,
        argv: *const *const c_char,
    ) -> *const c_char,
>;

#[repr(C)]
pub struct SwvJsCallbacks {
    pub user: *mut c_void,
    pub dispatch: SwvDispatch,
}

thread_local! {
    // The engine is intentionally leaked for the lifetime of the thread: JS_ShutDown
    // is optional and running it from a thread-local destructor during process exit
    // races with CRT/static teardown in the embedding process.
    static ENGINE: RefCell<Option<&'static JSEngine>> = const { RefCell::new(None) };
}

static BRIDGE: Mutex<Option<(usize, SwvDispatch)>> = Mutex::new(None);

fn engine_handle() -> Option<JSEngineHandle> {
    ENGINE.with(|cell| {
        let mut slot = cell.borrow_mut();
        if slot.is_none() {
            match JSEngine::init() {
                Ok(engine) => *slot = Some(Box::leak(Box::new(engine))),
                Err(_) => return None,
            }
        }
        slot.as_ref().map(|e| e.handle())
    })
}

pub struct SwvJs {
    runtime: Option<Runtime>,
    global_obj: *mut mozjs::jsapi::JSObject,
    global_root: *mut Value,
    error: CString,
}

impl SwvJs {
    fn set_error(&mut self, msg: &str) {
        let cleaned: String = msg.chars().map(|c| if c == '\0' { ' ' } else { c }).collect();
        self.error = CString::new(cleaned).unwrap_or_else(|_| CString::new("error").unwrap());
    }
}

unsafe extern "C" fn bridge_call(cx: *mut RawJSContext, argc: u32, vp: *mut Value) -> bool {
    let mut context = JSContext::from_ptr(NonNull::new(cx).unwrap());
    let args = CallArgs::from_vp(vp, argc);

    let result = catch_unwind(AssertUnwindSafe(|| -> Result<Option<CString>, ()> {
        if argc == 0 {
            return Ok(None);
        }
        // Convert every argument to a UTF-8 CString.
        let mut owned: Vec<CString> = Vec::with_capacity(argc as usize);
        for i in 0..argc {
            let arg = Handle::from_raw(args.get(i));
            let js = mozjs::rust::ToString(&mut context, arg);
            if js.is_null() {
                return Err(());
            }
            rooted!(&in(context) let s = js);
            let s = unsafe { jsstr_to_string(&context, NonNull::new(s.get()).unwrap()) };
            let c = CString::new(s).unwrap_or_else(|_| CString::new("").unwrap());
            owned.push(c);
        }
        let mut ptrs: Vec<*const c_char> = owned.iter().map(|c| c.as_ptr()).collect();
        let method = ptrs[0];
        let user = {
            let guard = BRIDGE.lock().unwrap();
            match *guard {
                Some((u, Some(f))) => {
                    let argv_ptr = if ptrs.len() > 1 { ptrs[1..].as_ptr() } else { ptr::null() };
                    let ret = f(u as *mut c_void, method, (ptrs.len() - 1) as u32, argv_ptr);
                    if ret.is_null() {
                        None
                    } else {
                        let bytes = unsafe { CStr::from_ptr(ret) }.to_bytes().to_vec();
                        Some(CString::new(bytes).unwrap_or_else(|_| CString::new("").unwrap()))
                    }
                }
                _ => None,
            }
        };
        let _ = &mut ptrs;
        let _ = &mut owned;
        Ok(user)
    }));

    match result {
        Ok(Ok(None)) => {
            args.rval().set(UndefinedValue());
            true
        }
        Ok(Ok(Some(cstr))) => {
            let js = JS_NewStringCopyZ(&mut context, cstr.as_ptr());
            if js.is_null() {
                args.rval().set(UndefinedValue());
                return true;
            }
            args.rval().set(StringValue(&*js));
            true
        }
        Ok(Err(())) => {
            ReportErrorASCII(&mut context, c"bridge argument conversion failed".as_ptr());
            false
        }
        Err(_) => {
            ReportErrorASCII(&mut context, c"internal error in host bridge".as_ptr());
            false
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn swv_js_create(callbacks: SwvJsCallbacks) -> *mut SwvJs {
    let result = catch_unwind(AssertUnwindSafe(|| -> Option<Box<SwvJs>> {
        let handle = engine_handle()?;
        let mut runtime = Runtime::new(handle);
        let cx = runtime.cx();
        let options = RealmOptions::default();

        rooted!(&in(cx) let global = JS_NewGlobalObject(
            cx,
            &SIMPLE_GLOBAL_CLASS,
            ptr::null_mut(),
            OnNewGlobalHookOption::FireOnNewGlobalHook,
            &*options,
        ));
        if global.get().is_null() {
            return None;
        }
        let global_obj = global.get();
        {
            let mut realm = AutoRealm::new_from_handle(cx, global.handle());
            let (global_handle, realm) = realm.global_and_reborrow();
            let context = realm;
            let f = JS_DefineFunction(
                context,
                global_handle,
                c"__swv_call".as_ptr(),
                Some(bridge_call),
                0,
                0,
            );
            if f.is_null() {
                return None;
            }
        }

        // Root the global object for the lifetime of the host.
        let root = Box::into_raw(Box::new(ObjectValue(global_obj)));
        if !AddRawValueRoot(cx.raw_cx(), root, c"swv_global".as_ptr()) {
            drop(Box::from_raw(root));
            return None;
        }

        {
            let mut guard = BRIDGE.lock().unwrap();
            *guard = Some((callbacks.user as usize, callbacks.dispatch));
        }

        Some(Box::new(SwvJs {
            runtime: Some(runtime),
            global_obj,
            global_root: root,
            error: CString::new("").unwrap(),
        }))
    }));

    match result {
        Ok(Some(host)) => Box::into_raw(host),
        _ => ptr::null_mut(),
    }
}

#[no_mangle]
pub unsafe extern "C" fn swv_js_destroy(host: *mut SwvJs) {
    if host.is_null() {
        return;
    }
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let mut boxed = Box::from_raw(host);
        if !boxed.global_root.is_null() {
            if let Some(rt) = boxed.runtime.as_mut() {
                let cx = rt.cx();
                RemoveRawValueRoot(cx.raw_cx(), boxed.global_root);
            }
            drop(Box::from_raw(boxed.global_root));
            boxed.global_root = ptr::null_mut();
        }
        if let Some(mut rt) = boxed.runtime.take() {
            let _ = rt.cx();
        }
        {
            let mut guard = BRIDGE.lock().unwrap();
            *guard = None;
        }
    }));
}

#[no_mangle]
pub unsafe extern "C" fn swv_js_eval(
    host: *mut SwvJs,
    code: *const c_char,
    len: usize,
    filename: *const c_char,
) -> i32 {
    if host.is_null() || code.is_null() {
        return -1;
    }
    let host = &mut *host;
    let bytes = std::slice::from_raw_parts(code as *const u8, len);
    let source = String::from_utf8_lossy(bytes).into_owned();
    let fname = if filename.is_null() {
        "script.js".to_string()
    } else {
        CStr::from_ptr(filename).to_string_lossy().into_owned()
    };

    let outcome = catch_unwind(AssertUnwindSafe(|| -> Result<(), String> {
        let rt = host.runtime.as_mut().ok_or_else(|| "JS runtime is not available".to_string())?;
        let cx = rt.cx();
        let fname_c = CString::new(fname.clone()).unwrap_or_else(|_| CString::new("script.js").unwrap());
        let options = CompileOptionsWrapper::new(cx, fname_c, 1);
        // Enter the realm for both the evaluation and error reporting.
        let gh = Handle::from_marked_location(&host.global_obj);
        let res = {
            let mut realm = AutoRealm::new_from_handle(cx, gh);
            let (global_handle, realm) = realm.global_and_reborrow();
            let context = realm;
            rooted!(&in(context) let mut rval = UndefinedValue());
            let r = evaluate_script(context, global_handle, &source, rval.handle_mut(), options);
            match r {
                Ok(()) => Ok(()),
                Err(()) => {
                    let mut msg = String::from("JavaScript error");
                    rooted!(&in(context) let mut ex = UndefinedValue());
                    if JS_GetPendingException(context, ex.handle_mut()) {
                        let js = mozjs::rust::ToString(context, ex.handle());
                        if !js.is_null() {
                            rooted!(&in(context) let sroot = js);
                            let s = jsstr_to_string(
                                &context,
                                NonNull::new(sroot.get()).unwrap(),
                            );
                            if !s.is_empty() {
                                msg = s;
                            }
                        }
                        JS_ClearPendingException(context);
                    }
                    Err(msg)
                }
            }
        };
        res
    }));

    match outcome {
        Ok(Ok(())) => 0,
        Ok(Err(msg)) => {
            host.set_error(&msg);
            1
        }
        Err(_) => {
            host.set_error("internal panic in JavaScript engine");
            2
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn swv_js_last_error(host: *mut SwvJs) -> *const c_char {
    if host.is_null() {
        return c"".as_ptr();
    }
    let host = &*host;
    host.error.as_ptr()
}

// Keep a reference so the import is considered used on all feature combinations.
#[allow(dead_code)]
fn _check_callargs(_a: &CallArgs) {}
