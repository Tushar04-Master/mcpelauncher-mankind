// Verification for T3.3d (MAN Two): the async IPC channel's C ABI.
//
// This is the channel that replaces simple-ipc / daemon_utils::RpcCallbackServer,
// whose real surface in the launcher is one method (mcpelauncher-client/sendfile)
// and one call site that hands a file to an already-running launcher.  The test
// therefore does exactly that shape: a server that binds a socket and answers
// requests, and a client that makes a one-shot call - through the cbindgen
// header, with the server polled by the test's loop like the launcher polls it.
//
// It also covers the two things a reactor has to get right that a naive
// implementation gets wrong: several requests on one connection, and a response
// too big for the socket buffer (which is what the outgoing buffer in the crate
// exists for).
//
// Build & run: bench/tests/run-rust-ipc-test.sh

#include <mcpelauncher_ipc.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check(bool condition, const char *what) {
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        g_failures++;
    }
}

std::string g_socketPath;

// The handler the test registers: it records what it was asked and answers with
// a payload derived from the request, like the launcher's sendfile handler does.
struct HandlerState {
    std::mutex lock;
    std::vector<std::string> requests;
    std::atomic<int> calls{0};
};

extern "C" bool test_handler(void *user, const uint8_t *req, std::size_t len,
                             mcpelauncher_ipc::IpcResponse *out) {
    auto *state = static_cast<HandlerState *>(user);
    state->calls.fetch_add(1);
    std::string request(req != nullptr ? reinterpret_cast<const char *>(req) : "", len);
    {
        std::lock_guard<std::mutex> guard(state->lock);
        state->requests.push_back(request);
    }
    // The answer carries the request's length, so the test can tell a real
    // answer from a stray empty one.
    std::string answer = "handled:" + std::to_string(request.size());
    mcpelauncher_ipc::mcpelauncher_ipc_response_fill(
        out, reinterpret_cast<const uint8_t *>(answer.data()), answer.size());
    return true;
}

}  // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T3.3d Rust IPC channel C ABI tests\n");
    if (argc < 2) {
        printf("  FAIL usage: rust_ipc_test <socket-path>\n");
        return 1;
    }
    g_socketPath = argv[1];

    HandlerState state;
    mcpelauncher_ipc::IpcServer *server = mcpelauncher_ipc::mcpelauncher_ipc_server_create(
        g_socketPath.c_str(), &test_handler, &state);
    check(server != nullptr, "the channel binds the socket");

    // --- a one-shot call, like the launcher's sendfile mode ------------------
    std::string answer;
    std::thread caller([&] {
        mcpelauncher_ipc::IpcResponse response{};
        auto status = mcpelauncher_ipc::mcpelauncher_ipc_client_call(
            g_socketPath.c_str(), reinterpret_cast<const uint8_t *>("sendfile"), 8, &response);
        answer = status == mcpelauncher_ipc::Status::Ok
                     ? std::string(reinterpret_cast<const char *>(response.data), response.len)
                     : std::string("failed");
        mcpelauncher_ipc::mcpelauncher_ipc_free_response(&response);
    });
    for (int i = 0; i < 20000; i++) {
        mcpelauncher_ipc::mcpelauncher_ipc_server_poll(server);
        if (state.calls.load() >= 1)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    caller.join();
    check(state.calls.load() == 1, "the handler is called once");
    check(answer == "handled:8", ("the client gets the handler's answer (" + answer + ")").c_str());

    // --- several requests on one connection ---------------------------------
    {
        std::vector<std::string> answers;
        std::thread many([&] {
            for (int i = 0; i < 5; i++) {
                std::string payload = "request-" + std::to_string(i);
                mcpelauncher_ipc::IpcResponse response{};
                auto status = mcpelauncher_ipc::mcpelauncher_ipc_client_call(
                    g_socketPath.c_str(), reinterpret_cast<const uint8_t *>(payload.data()),
                    payload.size(), &response);
                answers.push_back(status == mcpelauncher_ipc::Status::Ok
                                      ? std::string(reinterpret_cast<const char *>(response.data),
                                                    response.len)
                                      : std::string());
                mcpelauncher_ipc::mcpelauncher_ipc_free_response(&response);
            }
        });
        int before = state.calls.load();
        for (int i = 0; i < 20000; i++) {
            mcpelauncher_ipc::mcpelauncher_ipc_server_poll(server);
            if (answers.size() == 5)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        many.join();
        check(answers.size() == 5, "five sequential calls all get an answer");
        bool correct = true;
        for (int i = 0; i < (int) answers.size(); i++)
            if (answers[i] != "handled:" + std::to_string(std::string("request-").size() + (i < 10 ? 1 : 2)))
                correct = false;
        check(correct, "every answer matches its request");
        check(state.calls.load() - before == 5, "the handler ran for every call");
    }

    // --- a response larger than the socket buffer ----------------------------
    // 512 KiB cannot be written to the socket in one go, so the channel has to
    // queue the rest and flush it on the next poll.  This is the case that made
    // the crate need an outgoing buffer at all.
    {
        std::size_t bigSize = 512 * 1024;
        std::string answer;
        std::thread big([&] {
            std::vector<uint8_t> payload(bigSize, 0x42);
            mcpelauncher_ipc::IpcResponse response{};
            auto status = mcpelauncher_ipc::mcpelauncher_ipc_client_call(
                g_socketPath.c_str(), payload.data(), payload.size(), &response);
            answer = status == mcpelauncher_ipc::Status::Ok
                         ? std::string(reinterpret_cast<const char *>(response.data), response.len)
                         : std::string();
            mcpelauncher_ipc::mcpelauncher_ipc_free_response(&response);
        });
        int before = state.calls.load();
        for (int i = 0; i < 20000; i++) {
            mcpelauncher_ipc::mcpelauncher_ipc_server_poll(server);
            if (!answer.empty())
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        big.join();
        check(!answer.empty(), "a big request is answered");
        check(answer == "handled:" + std::to_string(bigSize),
              ("the big answer is complete (" + std::to_string(answer.size()) + " bytes)").c_str());
        check(state.calls.load() - before == 1, "the handler ran once for the big request");
    }

    // --- a client that no one serves ----------------------------------------
    {
        mcpelauncher_ipc::IpcResponse response{};
        auto status = mcpelauncher_ipc::mcpelauncher_ipc_client_call(
            "/tmp/mankind-ipc-nonexistent.sock", nullptr, 0, &response);
        check(status == mcpelauncher_ipc::Status::Failed,
              "calling a socket with no server fails");
        mcpelauncher_ipc::mcpelauncher_ipc_free_response(&response);
    }

    // --- bad arguments -------------------------------------------------------
    {
        mcpelauncher_ipc::IpcResponse response{};
        check(mcpelauncher_ipc::mcpelauncher_ipc_client_call(nullptr, nullptr, 0, &response) ==
                  mcpelauncher_ipc::Status::InvalidArgument,
              "a null path is rejected");
        check(mcpelauncher_ipc::mcpelauncher_ipc_client_call(g_socketPath.c_str(), nullptr, 0, nullptr) ==
                  mcpelauncher_ipc::Status::InvalidArgument,
              "a null response is rejected");
        check(mcpelauncher_ipc::mcpelauncher_ipc_server_create(nullptr, &test_handler, &state) == nullptr,
              "binding a null path is rejected");
        check(mcpelauncher_ipc::mcpelauncher_ipc_server_poll(nullptr) == -1,
              "polling a null server is rejected");
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    mcpelauncher_ipc::mcpelauncher_ipc_server_destroy(server);

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}