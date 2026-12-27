#pragma once
#include <memory>
#include <string>
#include <functional>

namespace lx {
struct ScriptResult
{
    bool success = false;
    int code = 0;
    std::string message;
    std::string url;
    std::string raw;
};

struct HttpResponse
{
    int statusCode = 0;
    std::string body;
    bool ok = false;
};

using HttpCallback = std::function<HttpResponse(const std::string& url,
                                                const std::string& method,
                                                const std::string& body,
                                                const std::string& contentType)>;

class QuickJSEngine
{
public:
    QuickJSEngine();
    ~QuickJSEngine();

    inline void setHttpCallback(HttpCallback cb) { httpCallback_ = std::move(cb); }
    inline HttpCallback& httpCallback() { return httpCallback_; }

    bool loadScript(const std::string& scriptCode);
    ScriptResult callRequestHandler(const std::string& id,
                                    const std::string& source,
                                    const std::string& quality);
    inline const std::string& lastError() const { return lastError_; }

    inline void setVerbose(bool v) { verbose_ = v; }
    inline bool verbose() const { return verbose_; }

private:
    void setupGlobals();
    void setupLxApi();
    void runEventLoop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    HttpCallback httpCallback_;
    std::string rawScript_;
    std::string lastError_;
    bool verbose_ = false;

};
} // namespace lx
