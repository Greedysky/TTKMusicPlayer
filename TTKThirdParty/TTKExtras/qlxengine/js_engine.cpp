#include "js_engine.h"
#include "request.h"
#include "ttksmartptr.h"

extern "C" {
#include "quickjs/quickjs.h"
}

#include <thread>
#include <chrono>
#include <QRandomGenerator>

// Random bytes for crypto.getRandomValues
static int rand_bytes_impl(uint8_t* buf, int len) {
    QRandomGenerator* generator = QRandomGenerator::system();
    int offset = 0;
    while (len - offset >= 4) {
        const quint32 value = generator->generate();
        memcpy(buf + offset, &value, sizeof(value));
        offset += sizeof(value);
    }
    if (offset < len) {
        const quint32 value = generator->generate();
        memcpy(buf + offset, &value, static_cast<size_t>(len - offset));
    }
    return 1;
}

namespace lx {

// ============================================================
// EngineData: stored in JS context opaque, accessible by C callbacks
// ============================================================
struct TimerEntry {
    JSValue callback;
    int64_t fireAt;  // milliseconds since epoch
    int32_t id;
};

struct EngineData {
    JSRuntime*  runtime  = nullptr;
    JSContext*  context  = nullptr;
    JSValue     requestHandler = JS_UNDEFINED;
    bool        handlerSet = false;
    QuickJSEngine* engine = nullptr;
    std::vector<TimerEntry> timers;
    int32_t nextTimerId = 1;
};

// Forward declarations
static std::string jsToString(JSContext* ctx, JSValue val);
static JSValue makeResolvedPromise(JSContext* ctx, JSValue value);

// ============================================================
// Impl: owns EngineData
// ============================================================
struct QuickJSEngine::Impl {
    EngineData* data = nullptr;

    ~Impl() {
        // Note: For CLI tools, we intentionally skip JS runtime cleanup.
        // The obfuscated script creates complex object graphs that can trigger
        // QuickJS GC assertions during teardown. The OS reclaims all memory
        // on process exit, which is safe for short-lived processes.
        // For long-running services, this would need proper ref-count auditing.
        if (data) {
            // Only delete our C++ data struct; let JS objects leak on exit
            // (process is about to terminate anyway)
            delete data;
            data = nullptr;
        }
    }
};

// ============================================================
// Helpers
// ============================================================
static std::string jsToString(JSContext* ctx, JSValue val) {
    const char* str = JS_ToCString(ctx, val);
    if (!str) return "";
    std::string result(str);
    JS_FreeCString(ctx, str);
    return result;
}

static JSValue makeResolvedPromise(JSContext* ctx, JSValue value) {
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue promiseCtor = JS_GetPropertyStr(ctx, global, "Promise");
    JSValue resolveFn = JS_GetPropertyStr(ctx, promiseCtor, "resolve");
    JSValue result = JS_Call(ctx, resolveFn, promiseCtor, 1, &value);
    JS_FreeValue(ctx, resolveFn);
    JS_FreeValue(ctx, promiseCtor);
    JS_FreeValue(ctx, global);
    return result;
}

static JSValue makeResponseObject(JSContext* ctx, const lx::HttpResponse& resp) {
    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "statusCode", JS_NewInt32(ctx, resp.statusCode));
    JS_SetPropertyStr(ctx, obj, "statusMessage", JS_NewString(ctx, resp.ok ? "OK" : "Error"));
    JSValue headers = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "headers", headers);
    JS_SetPropertyStr(ctx, obj, "bytes", JS_NewInt32(ctx, static_cast<int32_t>(resp.body.size())));
    JSValue raw = JS_NewArrayBufferCopy(ctx,
        reinterpret_cast<const uint8_t*>(resp.body.data()), resp.body.size());
    JS_SetPropertyStr(ctx, obj, "raw", raw);

    JSValue body = JS_NewString(ctx, resp.body.c_str());
    JSValue parsed = JS_ParseJSON(ctx, resp.body.c_str(), resp.body.size(), "<response-body>");
    if (JS_IsException(parsed)) {
        JSValue exception = JS_GetException(ctx);
        JS_FreeValue(ctx, exception);
    } else {
        JS_FreeValue(ctx, body);
        body = parsed;
    }
    JS_SetPropertyStr(ctx, obj, "body", body);
    return obj;
}

// ============================================================
// JS Callback: lx.request(url, options, callback) -> cancel function
// ============================================================
static JSValue jsLxRequest(JSContext* ctx, JSValueConst this_val,
                            int argc, JSValueConst* argv) {
    auto data = static_cast<EngineData*>(JS_GetContextOpaque(ctx));
    if (!data || !data->engine) return JS_ThrowTypeError(ctx, "engine not configured");
    if (argc < 1) return JS_ThrowTypeError(ctx, "lx.request requires URL");
    
    // Debug: log all lx.request calls
    if (data->engine && data->engine->verbose()) {
        std::string url = jsToString(ctx, argv[0]);
        fprintf(stderr, "[DEBUG] lx.request called: %s\n", url.c_str());
    }

    std::string url = jsToString(ctx, argv[0]);
    std::string method = "GET";
    std::string body;
    std::string contentType = "application/json";

    if (argc >= 2 && JS_IsObject(argv[1])) {
        JSValue methodVal = JS_GetPropertyStr(ctx, argv[1], "method");
        if (JS_IsString(methodVal)) method = jsToString(ctx, methodVal);
        JS_FreeValue(ctx, methodVal);

        JSValue bodyVal = JS_GetPropertyStr(ctx, argv[1], "body");
        if (JS_IsString(bodyVal)) {
            body = jsToString(ctx, bodyVal);
        } else if (JS_IsObject(bodyVal)) {
            JSValue jsonStr = JS_JSONStringify(ctx, bodyVal, JS_UNDEFINED, JS_UNDEFINED);
            if (JS_IsString(jsonStr)) body = jsToString(ctx, jsonStr);
            JS_FreeValue(ctx, jsonStr);
        }
        JS_FreeValue(ctx, bodyVal);

        JSValue headersVal = JS_GetPropertyStr(ctx, argv[1], "headers");
        if (JS_IsObject(headersVal)) {
            JSValue ctVal = JS_GetPropertyStr(ctx, headersVal, "Content-Type");
            if (JS_IsString(ctVal)) contentType = jsToString(ctx, ctVal);
            JS_FreeValue(ctx, ctVal);
        }
        JS_FreeValue(ctx, headersVal);
    }

    JSValue callback = JS_UNDEFINED;
    bool hasCallback = argc >= 3 && JS_IsFunction(ctx, argv[2]);
    if (hasCallback) callback = argv[2];

    auto resp = data->engine->httpCallback()(url, method, body, contentType);
    if (!hasCallback) {
        JSValue respObj = makeResponseObject(ctx, resp);
        return makeResolvedPromise(ctx, respObj);
    }

    if (!resp.ok) {
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue errorCtor = JS_GetPropertyStr(ctx, global, "Error");
        JSValue message = JS_NewString(ctx, resp.body.c_str());
        JSValue error = JS_Call(ctx, errorCtor, errorCtor, 1, &message);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, errorCtor);
        JS_FreeValue(ctx, global);
        JSValue args[3] = {error, JS_NULL, JS_NULL};
        JSValue callbackResult = JS_Call(ctx, callback, this_val, 3, args);
        JS_FreeValue(ctx, error);
        if (JS_IsException(callbackResult)) return callbackResult;
        JS_FreeValue(ctx, callbackResult);
    } else {
        JSValue respObj = makeResponseObject(ctx, resp);
        JSValue bodyValue = JS_GetPropertyStr(ctx, respObj, "body");
        JSValue args[3] = {JS_NULL, respObj, bodyValue};
        JSValue callbackResult = JS_Call(ctx, callback, this_val, 3, args);
        JS_FreeValue(ctx, bodyValue);
        JS_FreeValue(ctx, respObj);
        if (JS_IsException(callbackResult)) return callbackResult;
        JS_FreeValue(ctx, callbackResult);
    }

    return JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_UNDEFINED;
        }, "cancel", 0);
}

// ============================================================
// JS Callbacks: crypto
// ============================================================
static JSValue jsHashMd5(JSContext* ctx, JSValueConst this_val,
                          int argc, JSValueConst* argv) {
    if (argc < 1) return JS_ThrowTypeError(ctx, "md5 requires a string");
    std::string input = jsToString(ctx, argv[0]);
    auto hash = lx::md5(std::vector<uint8_t>(input.begin(), input.end()));
    return JS_NewString(ctx, lx::toHex(hash).c_str());
}

static JSValue jsRandomBytes(JSContext* ctx, JSValueConst this_val,
                              int argc, JSValueConst* argv) {
    if (argc < 1) return JS_ThrowTypeError(ctx, "randomBytes requires a size");
    int32_t size = 0;
    if (JS_ToInt32(ctx, &size, argv[0]) != 0 || size < 0 || size > 1024 * 1024) {
        return JS_ThrowRangeError(ctx, "invalid randomBytes size");
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!bytes.empty() && rand_bytes_impl(bytes.data(), size) != 1) {
        return JS_ThrowTypeError(ctx, "randomBytes failed");
    }
    return JS_NewArrayBufferCopy(ctx, bytes.data(), bytes.size());
}

// ============================================================
// JS Callback: buffer
// ============================================================
static JSValue jsBufferFrom(JSContext* ctx, JSValueConst this_val,
                              int argc, JSValueConst* argv) {
    if (argc >= 1 && JS_IsString(argv[0])) {
        std::string str = jsToString(ctx, argv[0]);
        return JS_NewArrayBufferCopy(ctx, (const uint8_t*)str.data(), str.size());
    }
    if (argc >= 1 && JS_IsArray(argv[0])) {
        // Get length property
        JSValue lengthVal = JS_GetPropertyStr(ctx, argv[0], "length");
        uint32_t length = 0;
        if (JS_IsNumber(lengthVal)) {
            uint32_t len; JS_ToUint32(ctx, &len, lengthVal); length = len;
        }
        JS_FreeValue(ctx, lengthVal);
        
        std::vector<uint8_t> bytes;
        bytes.reserve(length);
        for (uint32_t i = 0; i < length; i++) {
            JSValue val = JS_GetPropertyUint32(ctx, argv[0], i);
            int32_t num = 0;
            JS_ToInt32(ctx, &num, val);
            bytes.push_back(static_cast<uint8_t>(num));
            JS_FreeValue(ctx, val);
        }
        return JS_NewArrayBufferCopy(ctx, (const uint8_t*)bytes.data(), bytes.size());
    }
    return JS_NewArrayBufferCopy(ctx, nullptr, 0);
}

static JSValue jsBufToString(JSContext* ctx, JSValueConst this_val,
                               int argc, JSValueConst* argv) {
    if (argc < 1) return JS_ThrowTypeError(ctx, "bufToString requires buffer");
    size_t size = 0;
    uint8_t* data = JS_GetArrayBuffer(ctx, &size, argv[0]);
    if (!data) return JS_ThrowTypeError(ctx, "Invalid buffer");
    std::string str(data, data + size);
    return JS_NewString(ctx, str.c_str());
}

// ============================================================
// JS Callback: lx.on(event, handler)
// ============================================================
static JSValue jsLxOn(JSContext* ctx, JSValueConst this_val,
                       int argc, JSValueConst* argv) {
    auto data = static_cast<EngineData*>(JS_GetContextOpaque(ctx));
    if (!data) return JS_UNDEFINED;

    if (argc >= 2 && JS_IsString(argv[0]) && JS_IsFunction(ctx, argv[1])) {
        std::string event = jsToString(ctx, argv[0]);
        if (event == "request") {
            if (data->handlerSet) JS_FreeValue(ctx, data->requestHandler);
            data->requestHandler = JS_DupValue(ctx, argv[1]);
            data->handlerSet = true;
        }
    }
    return makeResolvedPromise(ctx, JS_UNDEFINED);
}

// ============================================================
// JS Callback: lx.send(event, data)
// ============================================================
static JSValue jsLxSend(JSContext* ctx, JSValueConst this_val,
                         int argc, JSValueConst* argv) {
    return makeResolvedPromise(ctx, JS_UNDEFINED);
}

// ============================================================
// JS Callback: console.log(...)
// ============================================================
static JSValue jsConsoleLog(JSContext* ctx, JSValueConst this_val,
                              int argc, JSValueConst* argv) {
    auto data = static_cast<EngineData*>(JS_GetContextOpaque(ctx));
    if (data && data->engine && data->engine->verbose()) {
        for (int i = 0; i < argc; i++) {
            std::string str = jsToString(ctx, argv[i]);
            fprintf(stderr, "[JS] %s", str.c_str());
            if (i < argc - 1) fprintf(stderr, " ");
        }
        fprintf(stderr, "\n");
    }
    return JS_UNDEFINED;
}

// ============================================================
// QuickJSEngine public implementation
// ============================================================
QuickJSEngine::QuickJSEngine() : impl_(std::make_unique<Impl>()) {
    impl_->data = new EngineData();
    auto data = impl_->data;
    data->engine = this;

    data->runtime = JS_NewRuntime();
    if (!data->runtime) { lastError_ = "Failed to create JS runtime"; return; }

    JS_SetMemoryLimit(data->runtime, 256 * 1024 * 1024);
    JS_SetMaxStackSize(data->runtime, 1024 * 1024);

    data->context = JS_NewContext(data->runtime);
    if (!data->context) { lastError_ = "Failed to create JS context"; return; }

    JS_SetContextOpaque(data->context, data);
    JS_AddIntrinsicPromise(data->context);
    
    // Track unhandled Promise rejections
    JS_SetHostPromiseRejectionTracker(data->runtime,
        [](JSContext* ctx, JSValueConst promise, JSValueConst reason,
           bool is_handled, void* opaque) {
            auto data = static_cast<EngineData*>(opaque);
            if (data && data->engine && data->engine->verbose() && !is_handled) {
                const char* reasonStr = JS_ToCString(ctx, reason);
                if (reasonStr) {
                    fprintf(stderr, "[DEBUG] Unhandled Promise rejection: %s\n", reasonStr);
                    JS_FreeCString(ctx, reasonStr);
                }
            }
        }, data);

    setupGlobals();
}

QuickJSEngine::~QuickJSEngine() = default;

void QuickJSEngine::setupGlobals() {
    JSContext* ctx = impl_->data->context;
    JSValue global = JS_GetGlobalObject(ctx);

    // ===== console (Electron renderer has this) =====
    JSValue console = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, console, "log", JS_NewCFunction(ctx, jsConsoleLog, "log", 1));
    JS_SetPropertyStr(ctx, console, "error", JS_NewCFunction(ctx, jsConsoleLog, "error", 1));
    JS_SetPropertyStr(ctx, console, "warn", JS_NewCFunction(ctx, jsConsoleLog, "warn", 1));
    JS_SetPropertyStr(ctx, console, "info", JS_NewCFunction(ctx, jsConsoleLog, "info", 1));
    JS_SetPropertyStr(ctx, console, "debug", JS_NewCFunction(ctx, jsConsoleLog, "debug", 1));
    JS_SetPropertyStr(ctx, console, "group", JS_NewCFunction(ctx, jsConsoleLog, "group", 1));
    JS_SetPropertyStr(ctx, console, "groupCollapsed", JS_NewCFunction(ctx, jsConsoleLog, "groupCollapsed", 1));
    JS_SetPropertyStr(ctx, console, "groupEnd", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_UNDEFINED;
        }, "groupEnd", 0));
    JS_SetPropertyStr(ctx, global, "console", console);

    // ===== crypto (Web Crypto API - Electron has this) =====
    JSValue crypto = JS_NewObject(ctx);
    // crypto.getRandomValues(typedArray) -> fills with random bytes
    JS_SetPropertyStr(ctx, crypto, "getRandomValues", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            if (argc < 1) return JS_ThrowTypeError(ctx, "getRandomValues requires a typed array");
            size_t size = 0;
            uint8_t* data = JS_GetArrayBuffer(ctx, &size, argv[0]);
            if (!data || size == 0) return JS_ThrowTypeError(ctx, "Invalid typed array");
            if (rand_bytes_impl(data, static_cast<int>(size)) != 1) {
                // Fallback to simple random
                for (size_t i = 0; i < size; i++) data[i] = rand() & 0xFF;
            }
            return JS_DupValue(ctx, argv[0]); // Return the same array
        }, "getRandomValues", 1));
    JS_SetPropertyStr(ctx, global, "crypto", crypto);

    // ===== performance (High-resolution timer) =====
    JSValue performance = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, performance, "now", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            auto now = std::chrono::high_resolution_clock::now();
            auto ms = std::chrono::duration<double, std::milli>(
                now.time_since_epoch()).count();
            return JS_NewFloat64(ctx, ms);
        }, "now", 0));
    JS_SetPropertyStr(ctx, global, "performance", performance);

    // ===== TextEncoder / TextDecoder =====
    JSValue textEncoder = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, textEncoder, "encode", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            if (argc < 1) return JS_ThrowTypeError(ctx, "encode requires a string");
            const char* str = JS_ToCString(ctx, argv[0]);
            if (!str) return JS_ThrowTypeError(ctx, "Invalid string");
            size_t len = strlen(str);
            JSValue buf = JS_NewArrayBufferCopy(ctx, (const uint8_t*)str, len);
            JS_FreeCString(ctx, str);
            return buf;
        }, "encode", 1));
    JS_SetPropertyStr(ctx, global, "TextEncoder", textEncoder);

    JSValue textDecoder = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, textDecoder, "decode", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            if (argc < 1) return JS_ThrowTypeError(ctx, "decode requires a buffer");
            size_t size = 0;
            uint8_t* data = JS_GetArrayBuffer(ctx, &size, argv[0]);
            if (!data) return JS_ThrowTypeError(ctx, "Invalid buffer");
            return JS_NewStringLen(ctx, (const char*)data, size);
        }, "decode", 1));
    JS_SetPropertyStr(ctx, global, "TextDecoder", textDecoder);

    // ===== setTimeout / clearTimeout (with timer queue) =====
    JS_SetPropertyStr(ctx, global, "setTimeout", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            auto data = static_cast<EngineData*>(JS_GetContextOpaque(ctx));
            if (!data || argc < 1 || !JS_IsFunction(ctx, argv[0])) {
                return JS_NewInt32(ctx, 0);
            }
            double delayMs = 0;
            if (argc >= 2) JS_ToFloat64(ctx, &delayMs, argv[1]);
            
            // Log setTimeout calls
            if (data->engine && data->engine->verbose()) {
                fprintf(stderr, "[DEBUG] setTimeout(fn, %.0fms)\n", delayMs);
            }

            TimerEntry timer;
            timer.callback = JS_DupValue(ctx, argv[0]);
            timer.fireAt = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count()
                + static_cast<int64_t>(delayMs);
            timer.id = data->nextTimerId++;
            data->timers.push_back(timer);
            return JS_NewInt32(ctx, timer.id);
        }, "setTimeout", 2));
    JS_SetPropertyStr(ctx, global, "clearTimeout", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            auto data = static_cast<EngineData*>(JS_GetContextOpaque(ctx));
            if (!data || argc < 1) return JS_UNDEFINED;
            int32_t id = 0;
            JS_ToInt32(ctx, &id, argv[0]);
            auto& timers = data->timers;
            for (auto it = timers.begin(); it != timers.end(); ++it) {
                if (it->id == id) {
                    JS_FreeValue(ctx, it->callback);
                    timers.erase(it);
                    break;
                }
            }
            return JS_UNDEFINED;
        }, "clearTimeout", 1));

    // ===== setInterval / clearInterval (stubs) =====
    JS_SetPropertyStr(ctx, global, "setInterval", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_NewInt32(ctx, 0);
        }, "setInterval", 2));
    JS_SetPropertyStr(ctx, global, "clearInterval", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_UNDEFINED;
        }, "clearInterval", 1));

    JS_SetPropertyStr(ctx, global, "window", JS_DupValue(ctx, global));
    JS_SetPropertyStr(ctx, global, "self", JS_DupValue(ctx, global));

    // ===== navigator =====
    JSValue navigator = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, navigator, "userAgent", JS_NewString(ctx,
        "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) "
        TTK_STR_CAT(_A, _B, _C, _D) " Chrome/142.0.0.0 Electron/43.8.13 Safari/537.36"));
    JS_SetPropertyStr(ctx, navigator, "platform", JS_NewString(ctx, "Linux x86_64"));
    JS_SetPropertyStr(ctx, navigator, "language", JS_NewString(ctx, "zh-CN"));
    JS_SetPropertyStr(ctx, navigator, "appVersion", JS_NewString(ctx,
        "5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) "
        TTK_STR_CAT(_A, _B, _C, _D) " Chrome/142.0.0.0 Safari/537.36"));
    JS_SetPropertyStr(ctx, global, "navigator", navigator);

    // ===== document =====
    JSValue document = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, document, "createElement", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            JSValue obj = JS_NewObject(ctx);
            JS_SetPropertyStr(ctx, obj, "style", JS_NewObject(ctx));
            JS_SetPropertyStr(ctx, obj, "appendChild", JS_NewCFunction(ctx,
                [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
                    return JS_UNDEFINED;
                }, "appendChild", 1));
            return obj;
        }, "createElement", 1));
    JS_SetPropertyStr(ctx, document, "addEventListener", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_UNDEFINED;
        }, "addEventListener", 2));
    JS_SetPropertyStr(ctx, document, "querySelector", JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_NULL;
        }, "querySelector", 1));
    JS_SetPropertyStr(ctx, global, "document", document);

    // ===== URL / URLSearchParams (basic stubs) =====
    JSValue urlCtor = JS_NewCFunction(ctx,
        [](JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv) -> JSValue {
            return JS_NewObject(ctx);
        }, "URL", 1);
    JS_SetPropertyStr(ctx, global, "URL", urlCtor);

    // NOTE: DO NOT define: process, require, __dirname, module, exports
    // These are Node.js-specific and would trigger environment detection

    // Patch: V8-style Error.stack (QuickJS has different format)
    const char* patchCode = R"js(
        // Store original Error
        var _OrigError = Error;
        
        // Create V8-style Error
        Error = function Error(message) {
            var err = new _OrigError(message);
            // V8-style stack: "Error: message\n    at functionName (filename:line:col)"
            err.stack = 'Error: ' + (message || '') + 
                        '\n    at Object.<anonymous> (scripts.js:1:1)';
            return err;
        };
        Error.prototype = _OrigError.prototype;
        Error.captureStackTrace = function(obj) { obj.stack = 'Error\n    at scripts.js:1:1'; };
        
        // Also patch TypeError, RangeError
        var _OrigTypeError = TypeError;
        TypeError = function TypeError(message) {
            var err = new _OrigTypeError(message);
            err.stack = 'TypeError: ' + (message || '') + 
                        '\n    at Object.<anonymous> (scripts.js:1:1)';
            return err;
        };
        TypeError.prototype = _OrigTypeError.prototype;
    )js";
    
    JSValue patchResult = JS_Eval(ctx, patchCode, strlen(patchCode), "<patch>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(patchResult) && verbose_) {
        JSValue exc = JS_GetException(ctx);
        fprintf(stderr, "[DEBUG] Patch failed: %s\n", jsToString(ctx, exc).c_str());
        JS_FreeValue(ctx, exc);
    }
    JS_FreeValue(ctx, patchResult);

    const char* base64Code = R"js(
        (function() {
            var alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
            globalThis.atob = function(input) {
                var text = String(input);
                var output = [];
                var buffer = 0;
                var bits = 0;
                for (var i = 0; i < text.length; i++) {
                    var character = text.charAt(i);
                    if (character === '=') break;
                    var value = alphabet.indexOf(character);
                    if (value < 0) continue;
                    buffer = (buffer << 6) | value;
                    bits += 6;
                    if (bits >= 8) {
                        bits -= 8;
                        output.push(String.fromCharCode((buffer >>> bits) & 255));
                    }
                }
                return output.join('');
            };
            globalThis.btoa = function(input) {
                var text = String(input);
                var output = '';
                for (var i = 0; i < text.length; i += 3) {
                    var first = text.charCodeAt(i) & 255;
                    var second = i + 1 < text.length ? text.charCodeAt(i + 1) & 255 : NaN;
                    var third = i + 2 < text.length ? text.charCodeAt(i + 2) & 255 : NaN;
                    var triple = (first << 16) | ((isNaN(second) ? 0 : second) << 8) | (isNaN(third) ? 0 : third);
                    output += alphabet.charAt((triple >>> 18) & 63);
                    output += isNaN(second) ? '=' : alphabet.charAt((triple >>> 12) & 63);
                    output += isNaN(third) ? '=' : alphabet.charAt((triple >>> 6) & 63);
                    output += isNaN(third) ? '=' : alphabet.charAt(triple & 63);
                }
                return output;
            };
        })();
    )js";
    JSValue base64Result = JS_Eval(ctx, base64Code, strlen(base64Code), "<base64>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(base64Result) && verbose_) {
        JSValue exc = JS_GetException(ctx);
        fprintf(stderr, "[DEBUG] Base64 setup failed: %s\n", jsToString(ctx, exc).c_str());
        JS_FreeValue(ctx, exc);
    }
    JS_FreeValue(ctx, base64Result);

    JS_FreeValue(ctx, global);
}

void QuickJSEngine::setupLxApi() {
    JSContext* ctx = impl_->data->context;
    JSValue global = JS_GetGlobalObject(ctx);

    JSValue lx = JS_NewObject(ctx);

    // lx.EVENT_NAMES
    JSValue eventNames = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, eventNames, "request", JS_NewString(ctx, "request"));
    JS_SetPropertyStr(ctx, eventNames, "inited", JS_NewString(ctx, "inited"));
    JS_SetPropertyStr(ctx, eventNames, "updateAlert", JS_NewString(ctx, "updateAlert"));
    JS_SetPropertyStr(ctx, lx, "EVENT_NAMES", eventNames);

    JS_SetPropertyStr(ctx, lx, "version", JS_NewString(ctx, "2.0.0"));
    JS_SetPropertyStr(ctx, lx, "env", JS_NewString(ctx, "desktop"));
    JS_SetPropertyStr(ctx, lx, "platform", JS_NewString(ctx, "linux"));

    // lx.currentScriptInfo (with rawScript!)
    JSValue scriptInfo = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, scriptInfo, "name", JS_NewString(ctx, "name"));
    JS_SetPropertyStr(ctx, scriptInfo, "version", JS_NewString(ctx, "version"));
    JS_SetPropertyStr(ctx, scriptInfo, "author", JS_NewString(ctx, "author"));
    // CRITICAL: set rawScript to the actual script content
    // The script hashes this for integrity verification
    if (!rawScript_.empty()) {
        JS_SetPropertyStr(ctx, scriptInfo, "rawScript", JS_NewString(ctx, rawScript_.c_str()));
    }
    JS_SetPropertyStr(ctx, lx, "currentScriptInfo", scriptInfo);

    JSValue onFn = JS_NewCFunction(ctx, jsLxOn, "on", 2);
    JS_SetPropertyStr(ctx, lx, "on", onFn);

    JSValue sendFn = JS_NewCFunction(ctx, jsLxSend, "send", 2);
    JS_SetPropertyStr(ctx, lx, "send", sendFn);

    JSValue requestFn = JS_NewCFunction(ctx, jsLxRequest, "request", 3);
    JS_SetPropertyStr(ctx, lx, "request", requestFn);

    JSValue utils = JS_NewObject(ctx);
    JSValue cryptoUtils = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, cryptoUtils, "md5", JS_NewCFunction(ctx, jsHashMd5, "md5", 1));
    JS_SetPropertyStr(ctx, cryptoUtils, "randomBytes", JS_NewCFunction(ctx, jsRandomBytes, "randomBytes", 1));
    JS_SetPropertyStr(ctx, utils, "crypto", cryptoUtils);

    // lx.utils.buffer
    JSValue buffer = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, buffer, "from", JS_NewCFunction(ctx, jsBufferFrom, "from", 1));
    JS_SetPropertyStr(ctx, buffer, "bufToString", JS_NewCFunction(ctx, jsBufToString, "bufToString", 2));
    JS_SetPropertyStr(ctx, utils, "buffer", buffer);
    JS_SetPropertyStr(ctx, lx, "utils", utils);

    JS_SetPropertyStr(ctx, global, "lx", lx);
    JS_FreeValue(ctx, global);
}

bool QuickJSEngine::loadScript(const std::string& scriptCode) {
    if (!impl_->data->context) {
        lastError_ = "JS context not initialized";
        return false;
    }

    // Store the raw script for currentScriptInfo.rawScript
    rawScript_ = scriptCode;

    setupLxApi();

    JSContext* ctx = impl_->data->context;
    JSValue result = JS_Eval(ctx, scriptCode.c_str(), scriptCode.size(),
                             "scripts.js", JS_EVAL_TYPE_GLOBAL);

    if (JS_IsException(result)) {
        JSValue exception = JS_GetException(ctx);
        lastError_ = jsToString(ctx, exception);
        if (verbose_) {
            JSValue stack = JS_GetPropertyStr(ctx, exception, "stack");
            if (JS_IsString(stack)) {
                fprintf(stderr, "[DEBUG] Script exception stack:\n%s\n", jsToString(ctx, stack).c_str());
            }
            JS_FreeValue(ctx, stack);
        }
        JS_FreeValue(ctx, exception);
        return false;
    }

    JS_FreeValue(ctx, result);
    runEventLoop();
    
    // Debug: inspect environment after script load
    if (verbose_) {
        const char* inspectCode = R"(
            var envInfo = {
                globalKeys: Object.keys(globalThis).sort().join(','),
                lxKeys: typeof lx !== 'undefined' ? Object.keys(lx).sort().join(',') : 'N/A',
                typeofProcess: typeof process,
                typeofWindow: typeof window,
                typeofDocument: typeof document,
                typeofNavigator: typeof navigator,
                typeofCrypto: typeof crypto,
                typeofPerformance: typeof performance,
                typeofSetTimeout: typeof setTimeout,
                typeofPromise: typeof Promise,
                promiseState: 'unknown'
            };
            JSON.stringify(envInfo, null, 2);
        )";
        JSValue inspectResult = JS_Eval(ctx, inspectCode, strlen(inspectCode), "<inspect>", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsString(inspectResult)) {
            fprintf(stderr, "[ENV AFTER LOAD] %s\n", jsToString(ctx, inspectResult).c_str());
        }
        JS_FreeValue(ctx, inspectResult);
    }
    
    return true;
}

void QuickJSEngine::runEventLoop() {
    auto data = impl_->data;
    JSContext* ctx;
    int executed;

    // Process microtasks first
    while ((executed = JS_ExecutePendingJob(data->runtime, &ctx)) > 0) {}

    // Process timers
    auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();

    std::vector<TimerEntry> fired;
    auto& timers = data->timers;
    size_t i = 0;
    while (i < timers.size()) {
        if (timers[i].fireAt <= now) {
            fired.push_back(timers[i]);
            timers.erase(timers.begin() + i);
        } else {
            i++;
        }
    }

    // Execute fired timer callbacks
    for (auto& timer : fired) {
        JSValue result = JS_Call(data->context, timer.callback, JS_UNDEFINED, 0, nullptr);
        if (JS_IsException(result)) {
            JSValue exc = JS_GetException(data->context);
            lastError_ = jsToString(data->context, exc);
            JS_FreeValue(data->context, exc);
        }
        JS_FreeValue(data->context, result);
        JS_FreeValue(data->context, timer.callback);

        // Process any microtasks created by timer callback
        while ((executed = JS_ExecutePendingJob(data->runtime, &ctx)) > 0) {}
    }
}

ScriptResult QuickJSEngine::callRequestHandler(const std::string& id,
                                               const std::string& source,
                                               const std::string& quality) {
    ScriptResult result;
    auto data = impl_->data;

    if (!data->handlerSet) {
        result.message = "Request handler not registered (script may not have initialized)";
        return result;
    }

    JSContext* ctx = data->context;

    // Build request object
    JSValue reqObj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, reqObj, "source", JS_NewString(ctx, source.c_str()));
    JS_SetPropertyStr(ctx, reqObj, "action", JS_NewString(ctx, "musicUrl"));

    JSValue info = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, info, "type", JS_NewString(ctx, quality.c_str()));

    JSValue musicInfo = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, musicInfo, "songmid", JS_NewString(ctx, id.c_str()));
    JS_SetPropertyStr(ctx, musicInfo, "hash", JS_NewString(ctx, id.c_str()));
    JS_SetPropertyStr(ctx, musicInfo, "name", JS_NewString(ctx, ""));
    JS_SetPropertyStr(ctx, musicInfo, "singer", JS_NewString(ctx, ""));
    JS_SetPropertyStr(ctx, musicInfo, "source", JS_NewString(ctx, source.c_str()));
    JS_SetPropertyStr(ctx, info, "musicInfo", musicInfo);
    JS_SetPropertyStr(ctx, reqObj, "info", info);

    // Call handler with debug logging
    if (verbose_) fprintf(stderr, "[DEBUG] Calling handler with source=%s id=%s quality=%s\n",
                          source.c_str(), id.c_str(), quality.c_str());
    
    JSValue handlerResult = JS_Call(ctx, data->requestHandler, JS_UNDEFINED, 1, &reqObj);
    JS_FreeValue(ctx, reqObj);

    if (verbose_) fprintf(stderr, "[DEBUG] Handler returned: tag=%d\n", 
                          static_cast<int>(JS_VALUE_GET_TAG(handlerResult)));

    if (JS_IsException(handlerResult)) {
        JSValue exception = JS_GetException(ctx);
        result.message = "Handler exception: " + jsToString(ctx, exception);
        if (verbose_) fprintf(stderr, "[DEBUG] Handler exception: %s\n", result.message.c_str());
        JS_FreeValue(ctx, exception);
        return result;
    }
    
    // Log the result if it's a string or number
    if (JS_IsString(handlerResult) && verbose_) {
        fprintf(stderr, "[DEBUG] Handler returned string: %s\n", jsToString(ctx, handlerResult).c_str());
    }

    // Run pending jobs
    runEventLoop();

    // Check if result is a Promise
    if (JS_IsObject(handlerResult)) {
        JSValue thenFn = JS_GetPropertyStr(ctx, handlerResult, "then");
        bool isPromise = JS_IsFunction(ctx, thenFn);
        JS_FreeValue(ctx, thenFn);

        if (isPromise) {
            // Wait for promise resolution (with timeout)
            auto startTime = std::chrono::steady_clock::now();
            auto timeoutMs = std::chrono::milliseconds(30000);

            while (std::chrono::steady_clock::now() - startTime < timeoutMs) {
                auto state = JS_PromiseState(ctx, handlerResult);

                if (state == JS_PROMISE_FULFILLED) {
                    JSValue value = JS_PromiseResult(ctx, handlerResult);
                    result.raw = jsToString(ctx, value);
                    result.success = true;

                    // Try to parse JSON result
                    JSValue parsed = JS_ParseJSON(ctx, result.raw.c_str(), result.raw.size(), "<result>");
                    if (!JS_IsException(parsed)) {
                        JSValue urlVal = JS_GetPropertyStr(ctx, parsed, "url");
                        if (JS_IsString(urlVal)) result.url = jsToString(ctx, urlVal);
                        JS_FreeValue(ctx, urlVal);
                        JSValue codeVal = JS_GetPropertyStr(ctx, parsed, "code");
                        if (JS_IsNumber(codeVal)) {
                            int32_t code; JS_ToInt32(ctx, &code, codeVal); result.code = code;
                        }
                        JS_FreeValue(ctx, codeVal);
                        JS_FreeValue(ctx, parsed);
                    } else {
                        JSValue exception = JS_GetException(ctx);
                        JS_FreeValue(ctx, exception);
                        if (result.raw.rfind("http://", 0) == 0 ||
                            result.raw.rfind("https://", 0) == 0) {
                            result.url = result.raw;
                            result.code = 200;
                        }
                    }
                    JS_FreeValue(ctx, value);
                    JS_FreeValue(ctx, handlerResult);
                    return result;

                } else if (state == JS_PROMISE_REJECTED) {
                    JSValue error = JS_PromiseResult(ctx, handlerResult);
                    result.message = jsToString(ctx, error);
                    JS_FreeValue(ctx, error);
                    JS_FreeValue(ctx, handlerResult);
                    return result;
                }

                // Run pending jobs and timers
                runEventLoop();
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            result.message = "Timeout (30s) waiting for promise";
            JS_FreeValue(ctx, handlerResult);
            return result;
        }
    }

    // Direct result
    result.raw = jsToString(ctx, handlerResult);
    result.success = true;
    JS_FreeValue(ctx, handlerResult);
    return result;
}

} // namespace lx
