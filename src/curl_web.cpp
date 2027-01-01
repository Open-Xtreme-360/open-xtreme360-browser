// SPDX-License-Identifier: GPL-3.0-or-later
#include "web.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <sys/socket.h>

#include <curl/curl.h>

namespace browser {
namespace {

constexpr long TOGETHER = 6, REDIRECTS = 8;

struct Cookies {
	CURLSH *share = nullptr;
	std::array<std::mutex, CURL_LOCK_DATA_LAST> locks;

	Cookies()
	{
		(void)curl_global_init(CURL_GLOBAL_DEFAULT);
		share = curl_share_init();
		curl_share_setopt(share, CURLSHOPT_SHARE, CURL_LOCK_DATA_COOKIE);
		curl_share_setopt(share, CURLSHOPT_USERDATA, this);
		curl_share_setopt(share, CURLSHOPT_LOCKFUNC, +[](CURL *, curl_lock_data data, curl_lock_access, void *user) {
			static_cast<Cookies *>(user)->locks[static_cast<size_t>(data)].lock();
		});
		curl_share_setopt(share, CURLSHOPT_UNLOCKFUNC, +[](CURL *, curl_lock_data data, void *user) {
			static_cast<Cookies *>(user)->locks[static_cast<size_t>(data)].unlock();
		});
	}
};

struct Transfer {
	const Ask *ask;
	size_t index;
	Answer answer;
	char error[CURL_ERROR_SIZE] = "";
};

size_t on_body(char *data, size_t size, size_t count, void *user)
{
	Transfer &transfer = *static_cast<Transfer *>(user);
	const size_t length = size * count;
	if (length > transfer.ask->bytes_max - transfer.answer.body.size())
		return 0;
	transfer.answer.body.append(data, length);
	return length;
}

// Far hosts are several times faster with more room for what arrives (xsdk's guide, "Downloading").
int on_socket(void *, curl_socket_t socket, curlsocktype)
{
	const int size = 255 * 1024;
	(void)setsockopt(socket, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
	return CURL_SOCKOPT_OK;
}

class CurlWeb final : public Web {
public:
	explicit CurlWeb(std::string_view authorities) : authorities_(authorities), multi_(curl_multi_init())
	{
		curl_multi_setopt(multi_, CURLMOPT_MAX_HOST_CONNECTIONS, 4L);
		curl_multi_setopt(multi_, CURLMOPT_MAXCONNECTS, TOGETHER);
	}
	~CurlWeb() override { curl_multi_cleanup(multi_); }

	void fetch(const std::vector<Ask> &asks, const std::function<void(size_t, Answer)> &on_answer, const std::atomic<bool> &stop) override
	{
		std::vector<CURL *> going;
		size_t next = 0;
		while (!stop && (next < asks.size() || !going.empty())) {
			while (next < asks.size() && going.size() < static_cast<size_t>(TOGETHER)) {
				CURL *const curl = start(asks[next], next);
				next++;
				if (curl)
					going.push_back(curl);
			}
			int running = 0, left = 0;
			curl_multi_perform(multi_, &running);
			while (const CURLMsg *const message = curl_multi_info_read(multi_, &left)) {
				if (message->msg != CURLMSG_DONE)
					continue;
				CURL *const curl = message->easy_handle;
				const std::unique_ptr<Transfer> transfer = finish(curl, message->data.result);
				going.erase(std::find(going.begin(), going.end(), curl));
				on_answer(transfer->index, std::move(transfer->answer));
			}
			if (running)
				curl_multi_poll(multi_, nullptr, 0, 50, nullptr);
		}
		for (CURL *const curl : going)
			(void)finish(curl, CURLE_ABORTED_BY_CALLBACK);
	}

private:
	CURL *start(const Ask &ask, size_t index)
	{
		static Cookies cookies;
		CURL *const curl = curl_easy_init();
		if (!curl)
			return nullptr;
		auto *const transfer = new Transfer{ &ask, index, {}, "" };
		curl_blob blob = { const_cast<char *>(authorities_.data()), authorities_.size(), CURL_BLOB_NOCOPY };
		curl_easy_setopt(curl, CURLOPT_PRIVATE, transfer);
		curl_easy_setopt(curl, CURLOPT_URL, ask.url.c_str());
		curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(curl, CURLOPT_MAXREDIRS, REDIRECTS);
		curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &blob);
		curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
		curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (compatible; litehtml)");
		curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");
		curl_easy_setopt(curl, CURLOPT_SHARE, cookies.share);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
		curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
		curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 15L);
		curl_easy_setopt(curl, CURLOPT_SOCKOPTFUNCTION, on_socket);
		curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, transfer->error);
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, transfer);
		if (ask.post) {
			curl_easy_setopt(curl, CURLOPT_POST, 1L);
			curl_easy_setopt(curl, CURLOPT_POSTFIELDS, ask.body.c_str());
			curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(ask.body.size()));
		}
		curl_multi_add_handle(multi_, curl);
		return curl;
	}

	std::unique_ptr<Transfer> finish(CURL *curl, CURLcode result)
	{
		Transfer *taken = nullptr;
		curl_easy_getinfo(curl, CURLINFO_PRIVATE, &taken);
		std::unique_ptr<Transfer> transfer(taken);
		long status = 0;
		const char *url = nullptr, *type = nullptr;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
		curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &url);
		curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &type);
		transfer->answer.url = url ? url : transfer->ask->url;
		transfer->answer.type = type ? type : "";
		if (result == CURLE_OK) {
			transfer->answer.status = static_cast<int>(status);
		} else {
			transfer->answer.body.clear();
			transfer->answer.error = transfer->error[0] ? transfer->error : curl_easy_strerror(result);
			transfer->answer.clock = result == CURLE_PEER_FAILED_VERIFICATION && transfer->answer.error.contains("validity starts in the future");
		}
		curl_multi_remove_handle(multi_, curl);
		curl_easy_cleanup(curl);
		return transfer;
	}

	std::string_view authorities_;
	CURLM *multi_;
};

} // namespace

std::unique_ptr<Web> open_web(std::string_view authorities) { return std::make_unique<CurlWeb>(authorities); }

} // namespace browser
