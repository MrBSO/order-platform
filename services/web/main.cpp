// Отдаёт страницу и пересылает запросы /api/<сервис>/... нужному сервису
#include <httplib.h>
#include <fstream>
#include <sstream>
#include <string>

void forward(const httplib::Request& req, httplib::Response& res) {
    httplib::Client client(req.matches[1].str() + "-service", 8080);
    client.set_read_timeout(15);
    std::string path = req.matches[2].str();
    auto answer = req.method == "GET"  ? client.Get(path)
                : req.method == "POST" ? client.Post(path, req.body, "application/json")
                                       : client.Put(path, req.body, "application/json");
    if (!answer) {
        res.status = 502;
        res.set_content(R"({"error":"сервис недоступен"})", "application/json");
        return;
    }
    res.status = answer->status;
    res.set_content(answer->body, "application/json");
}

int main() {
    httplib::Server server;
    server.Get("/", [](const httplib::Request&, httplib::Response& res) {
        std::ifstream file("/src/web/index.html");
        std::stringstream page;
        page << file.rdbuf();
        res.set_content(page.str(), "text/html; charset=utf-8");
    });
    const char* api = R"(/api/(order|inventory|delivery|analytics)(/[\w/]+))";
    server.Get(api, forward);
    server.Post(api, forward);
    server.Put(api, forward);
    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
