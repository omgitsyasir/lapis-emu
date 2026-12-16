#include "rpc.hpp"

#include <exception>
#include <filesystem>
#include <variant>

#include "prepare.hpp"
#include "request.hpp"

namespace lapis_prepare {
namespace {

using json = nlohmann::json;
using ordered = nlohmann::ordered_json;

std::string compact(const ordered &value) {
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

ordered head(const json &id) {
    ordered message = ordered::object();
    message["jsonrpc"] = "2.0";
    message["id"] = id;
    return message;
}

// The request's id when it is an integer or a string, else 1.
json id_of(const json &request) {
    auto it = request.find("id");
    if (it != request.end() && (it->is_number_integer() || it->is_string())) {
        return *it;
    }
    return 1;
}

std::string handle(const std::string &line, const Log &log, json &id) {
    json request = json::parse(line, nullptr, false);
    if (request.is_discarded() || !request.is_object()) {
        return error_line(id, parse_error("the request is not one JSON object on one line"));
    }
    id = id_of(request);
    auto method = request.find("method");
    if (method == request.end() || !method->is_string() || *method != "prepare") {
        return error_line(id, unknown_method("only the method prepare is known"));
    }
    auto params = request.find("params");
    auto parsed = parse_request(params == request.end() ? json() : *params);
    if (auto *error = std::get_if<PrepareError>(&parsed)) {
        return error_line(id, *error);
    }
    auto result = run_prepare(std::get<PrepareRequest>(parsed), log);
    if (auto *error = std::get_if<PrepareError>(&result)) {
        return error_line(id, *error);
    }
    return result_line(id, std::get<std::vector<std::string>>(result));
}

}  // namespace

std::string error_line(const json &id, const PrepareError &error) {
    ordered message = head(id);
    ordered data = ordered::object();
    data["code"] = error.code;
    data["retryable"] = error.retryable;
    ordered body = ordered::object();
    body["code"] = error.rpc_code;
    body["message"] = error.message;
    body["data"] = std::move(data);
    message["error"] = std::move(body);
    return compact(message);
}

std::string result_line(const json &id, const std::vector<std::string> &files) {
    ordered message = head(id);
    ordered result = ordered::object();
    result["files"] = files;
    message["result"] = std::move(result);
    return compact(message);
}

std::string handle_line(const std::string &line, const Log &log) noexcept {
    json id = 1;
    try {
        try {
            return handle(line, log, id);
        } catch (const std::filesystem::filesystem_error &e) {
            return error_line(id, write_failed(std::string("a file system call failed: ") +
                                               e.code().message()));
        } catch (const json::exception &) {
            return error_line(id, invalid_params("params could not be read"));
        } catch (const std::exception &) {
            return error_line(id, write_failed("the prepare failed unexpectedly"));
        } catch (...) {
            return error_line(id, write_failed("the prepare failed unexpectedly"));
        }
    } catch (...) {
        return "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32000,\"message\":\"the prepare "
               "failed unexpectedly\",\"data\":{\"code\":\"emulator.write_failed\",\"retryable\":"
               "true}}}";
    }
}

}  // namespace lapis_prepare
