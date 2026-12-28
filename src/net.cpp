#include "net.h"

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>

#include "disk.h"
#include "translation.h"

namespace dorli {

namespace {

constexpr int most_redirects = 5;
constexpr long patience = 15;               // seconds without a byte

struct Transfer {
    const std::atomic<bool>* stop;
    const Net::Progress* progress;
    std::string body;
    std::size_t max;
    bool too_large = false;
};

std::size_t on_data(char* data, std::size_t size, std::size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    if (t.body.size() + size * count > t.max) {
        t.too_large = true;
        return 0;
    }
    try {
        t.body.append(data, size * count);
    } catch (const std::bad_alloc&) {
        t.too_large = true;
        return 0;
    }
    return size * count;
}

int on_progress(void* user, curl_off_t total, curl_off_t done, curl_off_t, curl_off_t) {
    const auto& t = *static_cast<const Transfer*>(user);
    if (*t.stop) return 1;
    if (*t.progress) (*t.progress)(static_cast<std::uint64_t>(done), static_cast<std::uint64_t>(total));
    return 0;
}

#if !defined(_WIN32) && !defined(__APPLE__)
// Distributions keep the certificates in different places, and a program that brings its own TLS has to look for them.
std::string certificates() {
    for (const char* name : {"CURL_CA_BUNDLE", "SSL_CERT_FILE"}) {
        const std::string file = environment(name);
        if (!file.empty()) return file;
    }
    for (const char* file : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
                             "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem",
                             "/var/lib/ca-certificates/ca-bundle.pem"}) {
        if (file_exists(file)) return file;
    }
    return "";
}
#endif

bool starts_with(std::string_view text, std::string_view start) {
    return text.size() >= start.size() && std::equal(start.begin(), start.end(), text.begin(), [](char a, char b) {
               return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b + 32) : b);
           });
}

std::string escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto n = static_cast<unsigned char>(c);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-' || c == '~') {
            out += c;
        } else if (c == ' ') {
            out += '+';
        } else {
            out += {'%', "0123456789ABCDEF"[n >> 4], "0123456789ABCDEF"[n & 15]};
        }
    }
    return out;
}

}  // namespace

NotFound::NotFound() : NetError(to_translate("nothing was found")) {}

std::string with_parameters(std::string url, const Net::Parameters& parameters) {
    char mark = url.find('?') == url.npos ? '?' : '&';
    for (const auto& [name, value] : parameters) {
        url += mark + escaped(name) + "=" + escaped(value);
        mark = '&';
    }
    return url;
}

Json Net::json(const std::string& url, const Parameters& parameters, const std::atomic<bool>& stop) const {
    auto out = parse_json(get(with_parameters(url, parameters), stop));
    if (!out) throw NetError(to_translate("the answer cannot be understood"));
    return std::move(*out);
}

std::string Web::get(const std::string& start, const std::atomic<bool>& stop, std::size_t max, const Progress& progress) const {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    const std::unique_ptr<CURL, void (*)(CURL*)> handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle) throw NetError("libcurl");
    CURL* const c = handle.get();
    Transfer t{&stop, &progress, {}, max};
    char why[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(c, CURLOPT_USERAGENT, "dorli-cpp/" DORLI_VERSION);
    if (!progress) curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, patience);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, patience);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, why);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &t);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &t);
#if LIBCURL_VERSION_NUM >= 0x075700
    curl_easy_setopt(c, CURLOPT_QUICK_EXIT, 1L);        // do not wait for a slow name server when the user has stopped
#endif
#ifdef _WIN32
    curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT));    // as browsers do
#elif !defined(__APPLE__)
    static const std::string bundle = certificates();
    if (!bundle.empty()) curl_easy_setopt(c, CURLOPT_CAINFO, bundle.c_str());
#endif
    std::string url = start;
    bool again = true;
    for (int hop = 0; hop <= most_redirects;) {
        // The redirects are followed here, because none may lead away from https.
        if (!starts_with(url, "https://") && (only_https_ || !starts_with(url, "http://"))) {
            throw NetError(to_translate("the site has sent an address that is not safe"));
        }
        t.body.clear();
        why[0] = '\0';
        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        const CURLcode code = curl_easy_perform(c);
        if (stop) throw Stopped{};
        if (t.too_large) throw NetError(to_translate("the file is too large"));
        if (code != CURLE_OK) {
            // Busy sites drop a connection now and then, some of them while it is still being made.
            const bool dropped = code == CURLE_RECV_ERROR || code == CURLE_SEND_ERROR || code == CURLE_GOT_NOTHING || code == CURLE_SSL_CONNECT_ERROR;
            if (dropped && std::exchange(again, false)) {
                for (int i = 0; i < 10 && !stop; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            switch (code) {
                case CURLE_COULDNT_RESOLVE_HOST:
                case CURLE_COULDNT_RESOLVE_PROXY:
                case CURLE_COULDNT_CONNECT: throw NetError(to_translate("no connection to the site"));
                case CURLE_OPERATION_TIMEDOUT: throw NetError(to_translate("no answer"));
                case CURLE_PARTIAL_FILE:
                case CURLE_RECV_ERROR:
                case CURLE_GOT_NOTHING: throw NetError(to_translate("the connection was lost"));
                default: throw NetError(why[0] ? why : curl_easy_strerror(code));
            }
        }
        long status = 0;
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
        if (status >= 300 && status < 400) {
            const char* next = nullptr;
            curl_easy_getinfo(c, CURLINFO_REDIRECT_URL, &next);
            if (next) {
                url = std::string(next);
                ++hop;
                continue;
            }
        }
        if (status == 404) throw NotFound();
        if (status == 429) throw NetError(to_translate("too many requests, try again later"));
        if (status != 200) throw NetError("HTTP " + std::to_string(status));
        return std::move(t.body);
    }
    throw NetError(to_translate("the site sends from one address to another without end"));
}

Task::Task(std::function<void(const std::atomic<bool>&)> work)
    : thread_([this, work = std::move(work)] {
          try {
              work(stop_);
          } catch (...) {
              error_ = std::current_exception();
          }
          done_ = true;
      }) {}

Task::~Task() {
    stop_ = true;
    thread_.join();
}

void Task::result() {
    if (error_) std::rethrow_exception(error_);
}

}  // namespace dorli
