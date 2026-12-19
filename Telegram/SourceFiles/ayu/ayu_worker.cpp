// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ayu_worker.h"

#include "ayu/ayu_settings.h"
#include "ayu/data/ayu_database.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "apiwrap.h"

namespace AyuWorker {
namespace {

constexpr auto kInterval = crl::time(3000);
constexpr auto kRetentionSweepInterval = 60 * 60;

auto lastRetentionSweep = TimeId(0);
auto retentionApplied = false;

std::unordered_map<ID, bool> state;

void RunOnce();

base::Timer &WorkerTimer() {
	static auto timer = base::Timer([] {
		RunOnce();
	});
	return timer;
}

void LateInit() {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			const auto id = session->userId().bare;
			state[id] = true;
		}
	}
}

void RunOnce() {
	if (!Core::IsAppLaunched()
		|| !Core::App().domain().started()
		|| Core::Quitting()) {
		return;
	}

	if (state.empty()) {
		LateInit();
	}

	if (!retentionApplied) {
		retentionApplied = true;
		AyuDatabase::applyDeletedMessagesRetention(
			DeletedMessagesRetentionSeconds(
				AyuSettings::getInstance().deletedMessagesRetention()));
		AyuDatabase::removeExpiredDeletedMessages();
		lastRetentionSweep = base::unixtime::now();
	}

	const auto t = base::unixtime::now();

	if (t < lastRetentionSweep
		|| t - lastRetentionSweep >= kRetentionSweepInterval) {
		lastRetentionSweep = t;
		AyuDatabase::removeExpiredDeletedMessages();
	}

	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (account) {
			if (const auto session = account->maybeSession()) {
				const auto id = session->userId().bare;
				if (!state.contains(id)) {
					state[id] = true;
				}

				const auto &ghost = AyuSettings::ghost(session);
				if (!ghost.sendOfflinePacketAfterOnline()) {
					continue;
				}

				if (state[id] || session->user()->lastseen().isOnline(t)) {
					session->api().request(MTPaccount_UpdateStatus(
						MTP_bool(true)
					)).send();
					state[id] = false;

					DEBUG_LOG(("[AyuGram] Sent offline for account with id %1").arg(id));
				}
			}
		}
	}
}

} // namespace

void markAsOnline(not_null<Main::Session*> session) {
	state[session->userId().bare] = true;
	WorkerTimer().cancel();
	WorkerTimer().callEach(kInterval);
}

void initialize() {
	lastRetentionSweep = base::unixtime::now();
	WorkerTimer().callEach(kInterval);
}

} // namespace AyuWorker
