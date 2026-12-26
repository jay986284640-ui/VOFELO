#include <quickjs.h>
#include <iostream>
#include <string>
#include <fstream>
#include <filesystem>
#include <windows.h>
namespace
{
std::string Line()
{
    std::string s;
    while (s.size() <= 1048576)
    {
        int c = std::cin.get();
        if (c == '\n')
            return s;
        if (c == EOF)
            break;
        s.push_back(char(c));
    }
    throw 1;
}
JSValue Http(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv)
{
    if (argc != 1)
        return JS_ThrowTypeError(ctx, "request");
    auto value = JS_JSONStringify(ctx, argv[0], JS_UNDEFINED, JS_UNDEFINED);
    auto bytes = JS_ToCString(ctx, value);
    JS_FreeValue(ctx, value);
    if (!bytes)
        return JS_EXCEPTION;
    std::cout << "{\"http\":" << bytes << "}" << std::endl;
    JS_FreeCString(ctx, bytes);
    try
    {
        auto reply = Line();
        return JS_ParseJSON(ctx, reply.c_str(), reply.size(), "response");
    }
    catch (...)
    {
        return JS_ThrowInternalError(ctx, "service_error");
    }
}
int Run(JSRuntime* rt, JSContext* ctx, const wchar_t* file)
{
    auto request = Line();
    auto input = JS_ParseJSON(ctx, request.c_str(), request.size(), "input");
    if (JS_IsException(input))
        return 1;
    auto global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "request", input);
    JS_SetPropertyStr(ctx, global, "post", JS_NewCFunction(ctx, Http, "post", 1));
    std::ifstream f(std::filesystem::path(file), std::ios::binary);
    std::string source((std::istreambuf_iterator<char>(f)), {});
    if (source.size() > 1048576 || source.empty())
        return 2;
    auto compiled = JS_Eval(ctx, source.c_str(), source.size(), "main.js",
                            JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(compiled))
        return 3;
    auto module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled));
    auto evaluated = JS_EvalFunction(ctx, compiled);
    if (JS_IsException(evaluated))
        return 4;
    auto exports = JS_GetModuleNamespace(ctx, module);
    JS_SetPropertyStr(ctx, global, "plugin", exports);
    JS_FreeValue(ctx, evaluated);
    constexpr char invoke[] = R"JS((async()=>{
 if (request.probe) {
    if (typeof plugin[request.method] !== "function") throw new TypeError("entry");
    return {ready:true};
 }
 const storage=new Map();
 const ctx={config:request.config,http:{json:async value=>post(value)},storage,log:()=>{},signal:{aborted:false}};
 return await plugin[request.method](ctx,request.input);
 })())JS";
    auto promise = JS_Eval(ctx, invoke, sizeof(invoke) - 1, "invoke", JS_EVAL_TYPE_GLOBAL);
    JSContext* executing = nullptr;
    while (JS_IsJobPending(rt))
        if (JS_ExecutePendingJob(rt, &executing) < 0)
            return 5;
    if (JS_IsException(promise) || JS_PromiseState(ctx, promise) != JS_PROMISE_FULFILLED)
        return 6;
    auto answer = JS_PromiseResult(ctx, promise);
    auto json = JS_JSONStringify(ctx, answer, JS_UNDEFINED, JS_UNDEFINED);
    auto result = JS_ToCString(ctx, json);
    if (!result)
        return 7;
    std::cout << "{\"result\":" << result << "}" << std::endl;
    JS_FreeCString(ctx, result);
    JS_FreeValue(ctx, json);
    JS_FreeValue(ctx, answer);
    JS_FreeValue(ctx, promise);
    JS_FreeValue(ctx, global);
    return 0;
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
        return 1;
    JSRuntime* rt = JS_NewRuntime();
    if (!rt)
        return 2;
    JS_SetMemoryLimit(rt, 64 * 1024 * 1024);
    JS_SetMaxStackSize(rt, 512 * 1024);
    auto deadline = GetTickCount64() + 30000;
    JS_SetInterruptHandler(
        rt, [](JSRuntime*, void* p) -> int { return GetTickCount64() > *static_cast<ULONGLONG*>(p); },
        &deadline);
    auto ctx = JS_NewContext(rt);
    if (!ctx)
        return 3;
    try
    {
        auto result = Run(rt, ctx, argv[1]);
        if (!result)
        {
            JS_FreeContext(ctx);
            JS_FreeRuntime(rt);
        }
        return result;
    }
    catch (...)
    {
        return 4;
    }
}
