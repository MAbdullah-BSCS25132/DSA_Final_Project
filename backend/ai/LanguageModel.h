#pragma once
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string>
using namespace std;

// Any AI model we use must provide this one function.
// complete() returns false if the model could not be reached.
class LanguageModel {
public:
    virtual ~LanguageModel() = default;
    virtual bool complete(const string& prompt, string& output) = 0;
};

// Temporary model: sends the prompt to bridge/server.py on this computer.
class PythonModel : public LanguageModel {
    int port;

public:
    explicit PythonModel(int port = 9000) : port(port) {}

    bool complete(const string& prompt, string& output) override {
        output.clear();
        int sock = socket(AF_INET, SOCK_STREAM, 0);
        if (sock < 0) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons((uint16_t)port);
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        if (connect(sock, (sockaddr*)&addr, sizeof(addr)) < 0) {
            close(sock);
            return false;
        }

        string request = "POST /complete HTTP/1.0\r\n"
                         "Content-Type: text/plain\r\n"
                         "Content-Length: " + to_string(prompt.size()) + "\r\n\r\n" + prompt;
        size_t sent = 0;
        while (sent < request.size()) {
            ssize_t n = send(sock, request.data() + sent, request.size() - sent, MSG_NOSIGNAL);
            if (n <= 0) { close(sock); return false; }
            sent += (size_t)n;
        }

        string response;
        char buffer[4096];
        ssize_t n;
        while ((n = recv(sock, buffer, sizeof(buffer), 0)) > 0) response.append(buffer, (size_t)n);
        close(sock);

        size_t bodyStart = response.find("\r\n\r\n");
        if (n < 0 || bodyStart == string::npos) return false;
        if (response.substr(0, response.find("\r\n")).find(" 200") == string::npos) return false;
        output = response.substr(bodyStart + 4);
        return true;
    }
};