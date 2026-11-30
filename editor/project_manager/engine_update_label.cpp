/**************************************************************************/
/*  engine_update_label.cpp                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "engine_update_label.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/version.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "scene/main/http_request.h"
#include "scene/main/scene_tree.h"

bool EngineUpdateLabel::_can_check_updates() const {
	// Erethea: Development builds don't know their version, see erethea_update.h.
	return int(EDITOR_GET("network/connection/network_mode")) == EditorSettings::NETWORK_ONLINE &&
			UpdateMode(int(EDITOR_GET("network/connection/check_for_updates"))) != UpdateMode::DISABLED &&
			!EretheaUpdate::get_current_version().is_empty();
}

void EngineUpdateLabel::_check_update() {
	checked_update = true;
	_set_status(UpdateStatus::BUSY);
	// Erethea: Look for updates in the releases of the Erethea repository.
	const Vector<String> headers = { "Accept: application/vnd.github+json", "X-GitHub-Api-Version: 2022-11-28" };
	http->request(EretheaUpdate::RELEASES_URL, headers);
}

void EngineUpdateLabel::_http_request_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (p_result != OK) {
		_set_status(UpdateStatus::ERROR);
		_set_message(TTRC("Failed to check for updates. Error: %d."), theme_cache.error_color, p_result);
		return;
	}

	if (p_response_code != 200) {
		_set_status(UpdateStatus::ERROR);
		_set_message(TTRC("Failed to check for updates. Response code: %d."), theme_cache.error_color, p_response_code);
		return;
	}

	Array version_array;
	{
		const uint8_t *r = p_body.ptr();
		String s = String::utf8((const char *)r, p_body.size());

		Variant result = JSON::parse_string(s);
		if (result == Variant()) {
			_set_status(UpdateStatus::ERROR);
			_set_message(TTRC("Failed to parse version JSON."), theme_cache.error_color);
			return;
		}
		if (result.get_type() != Variant::ARRAY) {
			_set_status(UpdateStatus::ERROR);
			_set_message(TTRC("Received JSON data is not a valid version array."), theme_cache.error_color);
			return;
		}
		version_array = result;
	}

	UpdateMode update_mode = UpdateMode(int(EDITOR_GET("network/connection/check_for_updates")));
	if (update_mode == UpdateMode::AUTO) {
		if (_get_version_type(GODOT_VERSION_STATUS) == VersionType::STABLE) {
			update_mode = UpdateMode::NEWEST_STABLE;
		} else {
			update_mode = UpdateMode::NEWEST_UNSTABLE;
		}
	}
	bool stable_only = update_mode == UpdateMode::NEWEST_STABLE || update_mode == UpdateMode::NEWEST_PATCH;

	available_newer_version = String();
	for (const Variant &data_bit : version_array) {
		const Dictionary version_info = data_bit;

		const String base_version_string = version_info.get("name", "");
		const PackedStringArray version_bits = base_version_string.split(".");

		if (version_bits.size() < 2) {
			continue;
		}

		int minor = version_bits[1].to_int();
		if (version_bits[0].to_int() != GODOT_VERSION_MAJOR || minor < GODOT_VERSION_MINOR) {
			continue;
		}

		int patch = 0;
		if (version_bits.size() >= 3) {
			patch = version_bits[2].to_int();
		}

		if (minor == GODOT_VERSION_MINOR && patch < GODOT_VERSION_PATCH) {
			continue;
		}

		if (update_mode == UpdateMode::NEWEST_PATCH && minor > GODOT_VERSION_MINOR) {
			continue;
		}

		const Array releases = version_info.get("releases", Array());
		if (releases.is_empty()) {
			continue;
		}

		const Dictionary newest_release = releases[0];
		const String release_string = newest_release.get("name", "unknown");

		int release_index;
		VersionType release_type = _get_version_type(release_string, &release_index);

		if (minor > GODOT_VERSION_MINOR || patch > GODOT_VERSION_PATCH) {
			if (stable_only && release_type != VersionType::STABLE) {
				continue;
			}

			available_newer_version = vformat("%s-%s", base_version_string, release_string);
			break;
		}

		int current_version_index;
		VersionType current_version_type = _get_version_type(GODOT_VERSION_STATUS, &current_version_index);

		if (int(release_type) > int(current_version_type)) {
			break;
		}

		if (int(release_type) == int(current_version_type) && release_index <= current_version_index) {
			break;
		}

		available_newer_version = vformat("%s-%s", base_version_string, release_string);
		break;
	}

	if (!available_newer_version.is_empty()) {
		_set_status(UpdateStatus::UPDATE_AVAILABLE);
		_set_message(TTRC("Update available: %s."), theme_cache.update_color, available_newer_version);
	} else if (available_newer_version.is_empty()) {
		_set_status(UpdateStatus::UP_TO_DATE);
	}
}

void EngineUpdateLabel::_set_message(const String &p_message, const Color &p_color, const Variant &p_message_argument) {
	if (is_disabled()) {
		add_theme_color_override("font_disabled_color", p_color);
	} else {
		add_theme_color_override(SceneStringName(font_color), p_color);
	}
	current_message = p_message;
	message_argument = p_message_argument;
	_update_message();
}

void EngineUpdateLabel::_set_status(UpdateStatus p_status) {
	status = p_status;
	if (status == UpdateStatus::BUSY || status == UpdateStatus::UP_TO_DATE) {
		// Hide the label to prevent unnecessary distraction.
		hide();
		return;
	} else {
		show();
	}

	switch (status) {
		case UpdateStatus::OFFLINE: {
			set_disabled(false);
			if (int(EDITOR_GET("network/connection/network_mode")) == EditorSettings::NETWORK_OFFLINE) {
				_set_message(TTRC("Offline mode, update checks disabled."), theme_cache.disabled_color);
			} else {
				_set_message(TTRC("Update checks disabled."), theme_cache.disabled_color);
			}
			set_accessibility_live(AccessibilityServerEnums::AccessibilityLiveMode::LIVE_OFF);
			set_tooltip_text("");
			break;
		}

		case UpdateStatus::ERROR: {
			set_disabled(false);
			set_accessibility_live(AccessibilityServerEnums::AccessibilityLiveMode::LIVE_POLITE);
			set_tooltip_text(TTR("An error has occurred. Click to try again."));
		} break;

		case UpdateStatus::UPDATE_AVAILABLE: {
			set_disabled(false);
			set_accessibility_live(AccessibilityServerEnums::AccessibilityLiveMode::LIVE_POLITE);
			// Erethea: The update can be installed from here. Say what the
			// click does before it happens.
			if (_erethea_can_install_update()) {
				const String size = erethea_release.installer_size > 0 ? String::humanize_size(erethea_release.installer_size) : String("~100 MiB");
				set_tooltip_text(vformat(TTR("Click to download the update (%s) and install it. Erethea closes to install it and opens again at the end, so save your work first."), size));
			} else {
				set_tooltip_text(TTR("Click to open download page."));
			}
		} break;

		default: {
		}
	}
}

void EngineUpdateLabel::_update_message() {
	if (message_argument.get_type() == Variant::NIL) {
		set_text(TTR(current_message));
	} else if (message_argument.get_type() == Variant::ARRAY) {
		// Erethea: A message with several arguments, like the download's progress.
		bool error = false;
		const Array arguments = message_argument;
		set_text(TTR(current_message).sprintf(arguments, &error));
	} else {
		set_text(vformat(TTR(current_message), message_argument));
	}
}

EngineUpdateLabel::VersionType EngineUpdateLabel::_get_version_type(const String &p_string, int *r_index) const {
	VersionType type = VersionType::UNKNOWN;
	String index_string;

	static HashMap<String, VersionType> type_map;
	if (type_map.is_empty()) {
		type_map["stable"] = VersionType::STABLE;
		type_map["rc"] = VersionType::RC;
		type_map["beta"] = VersionType::BETA;
		type_map["alpha"] = VersionType::ALPHA;
		type_map["dev"] = VersionType::DEV;
	}

	for (const KeyValue<String, VersionType> &kv : type_map) {
		if (p_string.begins_with(kv.key)) {
			index_string = p_string.trim_prefix(kv.key);
			type = kv.value;
			break;
		}
	}

	if (r_index) {
		if (index_string.is_empty()) {
			*r_index = DEV_VERSION;
		} else {
			*r_index = index_string.to_int();
		}
	}
	return type;
}

String EngineUpdateLabel::_extract_sub_string(const String &p_line) const {
	int j = p_line.find_char('"') + 1;
	return p_line.substr(j, p_line.find_char('"', j) - j);
}

void EngineUpdateLabel::_notification(int p_what) {
	switch (p_what) {
		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (!EditorSettings::get_singleton()->check_changed_settings_in_group("network/connection")) {
				break;
			}

			if (_can_check_updates()) {
				_check_update();
			} else {
				http->cancel_request();
				_set_status(UpdateStatus::OFFLINE);
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			theme_cache.default_color = get_theme_color(SceneStringName(font_color), "Button");
			theme_cache.disabled_color = get_theme_color("font_disabled_color", "Button");
			theme_cache.error_color = get_theme_color("error_color", EditorStringName(Editor));
			theme_cache.update_color = get_theme_color("warning_color", EditorStringName(Editor));
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			if (!current_message.is_empty()) {
				_update_message();
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			// Erethea: The download's progress.
			_erethea_update_progress();
		} break;

		case NOTIFICATION_READY: {
			if (_can_check_updates()) {
				_check_update();
			} else {
				_set_status(UpdateStatus::OFFLINE);
			}
		} break;
	}
}

void EngineUpdateLabel::_bind_methods() {
	ADD_SIGNAL(MethodInfo("offline_clicked"));
}

void EngineUpdateLabel::pressed() {
	switch (status) {
		case UpdateStatus::OFFLINE: {
			emit_signal("offline_clicked");
		} break;

		case UpdateStatus::ERROR: {
			// Erethea: Try again what failed.
			switch (erethea_retry) {
				case EretheaRetry::DOWNLOAD: {
					_erethea_install_update();
				} break;
				case EretheaRetry::SHOW_INSTALLER: {
					OS::get_singleton()->shell_show_in_file_manager(erethea_installer_path, true);
				} break;
				default: {
					_check_update();
				}
			}
		} break;

		case UpdateStatus::UPDATE_AVAILABLE: {
			// Erethea: Install the update, or open its release page.
			_erethea_install_update();
		} break;

		default: {
		}
	}
}

EngineUpdateLabel::EngineUpdateLabel() {
	set_underline_mode(UNDERLINE_MODE_ON_HOVER);
	set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);

	http = memnew(HTTPRequest);
	http->set_https_proxy(EDITOR_GET("network/http_proxy/host"), EDITOR_GET("network/http_proxy/port"));
	http->set_timeout(10.0);
	add_child(http);
	// Erethea: Look for updates in the releases of the Erethea repository.
	http->connect("request_completed", callable_mp(this, &EngineUpdateLabel::_erethea_releases_received));

	erethea_download = memnew(HTTPRequest);
	erethea_download->set_https_proxy(EDITOR_GET("network/http_proxy/host"), EDITOR_GET("network/http_proxy/port"));
	add_child(erethea_download);
	erethea_download->connect("request_completed", callable_mp(this, &EngineUpdateLabel::_erethea_download_completed));
}

// Erethea: Updates from the releases of the Erethea repository.

bool EngineUpdateLabel::_erethea_can_install_update() const {
	return EretheaUpdate::can_install_update() && !erethea_release.installer_url.is_empty();
}

void EngineUpdateLabel::_erethea_releases_received(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (p_result != HTTPRequest::RESULT_SUCCESS || p_response_code != 200) {
		_erethea_show_problem(TTRC("Couldn't look for updates: %s"), EretheaUpdate::get_request_problem(p_result, p_response_code), String(), EretheaRetry::CHECK);
		return;
	}

	const Variant releases = JSON::parse_string(String::utf8((const char *)p_body.ptr(), p_body.size()));
	if (releases.get_type() != Variant::ARRAY) {
		_erethea_show_problem(TTRC("Couldn't look for updates: %s"), TTR("GitHub's answer can't be read."), String(), EretheaRetry::CHECK);
		return;
	}

	const String current_version = EretheaUpdate::get_current_version();
	UpdateMode update_mode = UpdateMode(int(EDITOR_GET("network/connection/check_for_updates")));
	if (update_mode == UpdateMode::AUTO) {
		update_mode = EretheaUpdate::is_prerelease(current_version) ? UpdateMode::NEWEST_UNSTABLE : UpdateMode::NEWEST_STABLE;
	}
	const bool stable_only = EretheaUpdate::is_stable_only(update_mode == UpdateMode::NEWEST_STABLE || update_mode == UpdateMode::NEWEST_PATCH, EDITOR_GET("erethea/update/prereleases"));
	const bool patch_only = update_mode == UpdateMode::NEWEST_PATCH;

	erethea_release = EretheaUpdate::Release();
	if (EretheaUpdate::find_newer_release(releases, current_version, stable_only, patch_only, erethea_release)) {
		// The short name with the date and the commit, as the new version
		// shows it in its window.
		available_newer_version = erethea_release.label;
		_set_status(UpdateStatus::UPDATE_AVAILABLE);
		_set_message(TTRC("Update available: %s."), theme_cache.update_color, available_newer_version);
	} else {
		available_newer_version = String();
		_set_status(UpdateStatus::UP_TO_DATE);
	}
}

void EngineUpdateLabel::_erethea_install_update() {
	if (!_erethea_can_install_update()) {
		OS::get_singleton()->shell_open(erethea_release.page_url.is_empty() ? String(EretheaUpdate::RELEASES_PAGE_URL) : erethea_release.page_url);
		return;
	}

	status = UpdateStatus::BUSY;
	set_disabled(true);
	set_tooltip_text(TTR("Erethea closes to install the update when the download ends."));
	_set_message(TTRC("Downloading update %s..."), theme_cache.default_color, erethea_release.label);

	erethea_download->set_download_file(EretheaUpdate::get_installer_download_path(erethea_release.version));
	const Error err = erethea_download->request(erethea_release.installer_url);
	if (err != OK) {
		_erethea_download_failed(vformat(TTR("error %d."), err));
		return;
	}
	set_process_internal(true);
}

void EngineUpdateLabel::_erethea_update_progress() {
	if (status != UpdateStatus::BUSY || erethea_download->get_http_client_status() != HTTPClient::STATUS_BODY) {
		return;
	}
	const int64_t downloaded = erethea_download->get_downloaded_bytes();
	int64_t total = erethea_download->get_body_size();
	if (total <= 0) {
		total = erethea_release.installer_size;
	}
	if (total > 0) {
		const int percent = CLAMP(int(downloaded * 100 / total), 0, 100);
		_set_message(TTRC("Downloading update %s: %d%% (%s of %s)..."), theme_cache.default_color,
				varray(erethea_release.label, percent, String::humanize_size(downloaded), String::humanize_size(total)));
	} else {
		_set_message(TTRC("Downloading update %s: %s..."), theme_cache.default_color,
				varray(erethea_release.label, String::humanize_size(downloaded)));
	}
}

void EngineUpdateLabel::_erethea_download_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	set_process_internal(false);
	if (p_result != HTTPRequest::RESULT_SUCCESS || p_response_code != 200) {
		_erethea_download_failed(EretheaUpdate::get_request_problem(p_result, p_response_code, erethea_download->get_download_file().get_base_dir()));
		return;
	}

	const String path = erethea_download->get_download_file();
	if (!erethea_release.installer_sha256.is_empty() && FileAccess::get_sha256(path) != erethea_release.installer_sha256) {
		_erethea_download_failed(TTR("the file arrived damaged (it isn't the same as the one on GitHub)."));
		return;
	}

	_set_message(TTRC("Opening the installer of update %s..."), theme_cache.default_color, erethea_release.label);
	const Error err = EretheaUpdate::launch_installer(path);
	if (err != OK) {
		// Windows didn't run it, usually Smart App Control or an antivirus
		// stopping a program without a digital signature. The file stays
		// where it is, so that it can be run by hand.
		erethea_installer_path = path;
		set_disabled(false);
		_erethea_show_problem(TTRC("Windows didn't open the installer of update %s."), erethea_release.label,
				vformat(TTR("Smart App Control or an antivirus may block programs without a digital signature. The installer is in %s.\nClick to open its folder and run it yourself."), path),
				EretheaRetry::SHOW_INSTALLER);
		return;
	}

	// The installer replaces this editor, then starts it again.
	get_tree()->quit();
}

void EngineUpdateLabel::_erethea_download_failed(const String &p_problem) {
	set_process_internal(false);
	const String path = erethea_download->get_download_file();
	if (!path.is_empty() && FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	set_disabled(false);
	_erethea_show_problem(TTRC("Couldn't download the update: %s"), p_problem, String(), EretheaRetry::DOWNLOAD);
}

void EngineUpdateLabel::_erethea_show_problem(const String &p_message, const Variant &p_message_argument, const String &p_details, EretheaRetry p_retry) {
	// The problem stays in the corner, in words, until the click that tries
	// again.
	erethea_retry = p_retry;
	_set_status(UpdateStatus::ERROR);
	_set_message(p_message, theme_cache.error_color, p_message_argument);
	if (!p_details.is_empty()) {
		set_tooltip_text(p_details);
	} else {
		set_tooltip_text(TTR("Click to try again."));
	}
}
