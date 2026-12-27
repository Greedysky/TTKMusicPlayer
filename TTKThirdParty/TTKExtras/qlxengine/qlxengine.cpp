#include "qlxengine.h"
#include "js_engine.h"
#include "request.h"

#include <fstream>
#include <sstream>

namespace {
static TTKString readScriptFile(const TTKString &path)
{
    std::ifstream file(path);
    if(!file)
    {
        throw std::runtime_error("cannot open script: " + path);
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

static lx::HttpResponse bridgeHttp(const TTKString &url, const TTKString &method, const TTKString &body, const TTKString &contentType)
{
    lx::HttpResponse response;
    try
    {
        if(method == "GET" || method == "get")
        {
            response.body = lx::httpGet(url);
        }
        else
        {
            response.body = lx::httpPost(url, body, contentType);
        }

        response.statusCode = 200;
        response.ok = true;
    }
    catch(const std::exception& error)
    {
        response.statusCode = 0;
        response.body = TTKString("{\"error\":\"") + error.what() + "\"}";
        response.ok = false;
    }
    return response;
}
} // namespace


namespace lx {
QString parse(const Data &data)
{
    const TTKString &source = data.m_source.toStdString();
    const TTKString &id = data.m_id.toStdString();
    const TTKString &quality = data.m_quality.toStdString();
    const TTKString &scriptPath = data.m_filePath.toStdString();

    try
    {
        lx::QuickJSEngine engine;
        engine.setHttpCallback(bridgeHttp);

        const TTKString script = readScriptFile(scriptPath);
        if(!engine.loadScript(script))
        {
            TTK_ERROR_STREAM("QuickJS load failed: " << engine.lastError().data());
            return {};
        }

        const lx::ScriptResult result = engine.callRequestHandler(id, source, quality);
        if (!result.success || result.url.empty())
        {
            TTK_ERROR_STREAM("Resolve failed: " << result.message.data());
            if(!result.raw.empty())
            {
                TTK_ERROR_STREAM("Raw response: " << result.raw.data());
            }
            return {};
        }

        return QString::fromStdString(result.url);
    }
    catch(const std::exception& error)
    {
        TTK_ERROR_STREAM("Error: " << error.what());
        return {};
    }
}
}
