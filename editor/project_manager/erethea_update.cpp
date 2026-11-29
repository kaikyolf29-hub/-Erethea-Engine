/**************************************************************************/
/*  erethea_update.cpp                                                    */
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

#include "erethea_update.h"

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/variant/dictionary.h"
#include "core/version.h"
#include "scene/main/http_request.h"

static const String BUILD_NAME_PREFIX = "erethea-";

String EretheaUpdate::get_version_from_build_name(const String &p_build_name) {
	if (!p_build_name.begins_with(BUILD_NAME_PREFIX)) {
		return String();
	}
	const String version = p_build_name.trim_prefix(BUILD_NAME_PREFIX);
	return is_valid_version(version) ? version : String();
}

String EretheaUpdate::get_current_version() {
	return get_version_from_build_name(GODOT_VERSION_BUILD);
}

String EretheaUpdate::get_version_label(const String &p_version, uint64_t p_commit_time, const String &p_commit_hash) {
	PackedStringArray parts;
	parts.push_back(p_version.is_empty() ? String("Erethea (development build)") : "Erethea " + get_display_version(p_version));
	if (p_commit_time > 0) {
		parts.push_back(Time::get_singleton()->get_date_string_from_unix_time(p_commit_time));
	}
	if (!p_commit_hash.is_empty()) {
		parts.push_back(p_commit_hash.left(9));
	}
	return String::utf8(" · ").join(parts);
}

String EretheaUpdate::get_current_version_label() {
	return get_version_label(get_current_version(), GODOT_VERSION_TIMESTAMP, GODOT_VERSION_HASH);
}

// Splits "1.2.3-beta.4" into its numbers and its prerelease part.
static bool _parse_version(const String &p_version, int r_numbers[3], String &r_prerelease) {
	String version = p_version.strip_edges().trim_prefix("v");
	const int dash = version.find_char('-');
	r_prerelease = dash >= 0 ? version.substr(dash + 1) : String();
	if (dash >= 0) {
		version = version.substr(0, dash);
	}
	if (dash >= 0 && r_prerelease.is_empty()) {
		return false;
	}

	const PackedStringArray parts = version.split(".");
	if (parts.size() < 1 || parts.size() > 3) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		r_numbers[i] = 0;
		if (i < parts.size()) {
			if (parts[i].is_empty() || !parts[i].is_valid_int()) {
				return false;
			}
			r_numbers[i] = parts[i].to_int();
			if (r_numbers[i] < 0) {
				return false;
			}
		}
	}
	return true;
}

bool EretheaUpdate::is_valid_version(const String &p_version) {
	int numbers[3];
	String prerelease;
	return _parse_version(p_version, numbers, prerelease);
}

bool EretheaUpdate::is_prerelease(const String &p_version) {
	int numbers[3];
	String prerelease;
	return _parse_version(p_version, numbers, prerelease) && !prerelease.is_empty();
}

String EretheaUpdate::get_display_version(const String &p_version) {
	int numbers[3];
	String prerelease;
	if (!_parse_version(p_version, numbers, prerelease)) {
		return p_version;
	}
	String name = itos(numbers[0]) + "." + itos(numbers[1]);
	if (numbers[2] != 0) {
		name += "." + itos(numbers[2]);
	}
	// The counter after the stage ("beta.2") only tells Erethea's releases
	// apart; the date and the commit do that for people.
	const String stage = prerelease.get_slicec('.', 0);
	if (!stage.is_empty() && !stage.is_valid_int()) {
		name += " " + stage;
	}
	return name;
}

// Compares prerelease parts like SemVer: identifiers separated by dots,
// numeric ones compared as numbers and before alphanumeric ones.
static int _compare_prerelease(const String &p_a, const String &p_b) {
	const PackedStringArray a = p_a.split(".");
	const PackedStringArray b = p_b.split(".");
	for (int i = 0; i < MIN(a.size(), b.size()); i++) {
		const bool a_number = a[i].is_valid_int();
		const bool b_number = b[i].is_valid_int();
		if (a_number && b_number) {
			const int64_t diff = a[i].to_int() - b[i].to_int();
			if (diff != 0) {
				return diff < 0 ? -1 : 1;
			}
		} else if (a_number != b_number) {
			return a_number ? -1 : 1;
		} else {
			const int cmp = a[i].casecmp_to(b[i]);
			if (cmp != 0) {
				return cmp;
			}
		}
	}
	return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}

int EretheaUpdate::compare_versions(const String &p_a, const String &p_b) {
	int a[3];
	int b[3];
	String a_prerelease;
	String b_prerelease;
	if (!_parse_version(p_a, a, a_prerelease) || !_parse_version(p_b, b, b_prerelease)) {
		return 0;
	}
	for (int i = 0; i < 3; i++) {
		if (a[i] != b[i]) {
			return a[i] < b[i] ? -1 : 1;
		}
	}
	if (a_prerelease.is_empty() || b_prerelease.is_empty()) {
		// A release comes after its prereleases.
		return a_prerelease.is_empty() == b_prerelease.is_empty() ? 0 : (a_prerelease.is_empty() ? 1 : -1);
	}
	return _compare_prerelease(a_prerelease, b_prerelease);
}

bool EretheaUpdate::is_stable_only(bool p_stable_mode, bool p_include_prereleases) {
	return p_stable_mode && !p_include_prereleases;
}

bool EretheaUpdate::find_newer_release(const Array &p_releases, const String &p_current, bool p_stable_only, bool p_patch_only, Release &r_release) {
	int current[3];
	String current_prerelease;
	if (!_parse_version(p_current, current, current_prerelease)) {
		return false;
	}

	bool found = false;
	for (const Variant &item : p_releases) {
		if (item.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary release = item;
		if (bool(release.get("draft", false))) {
			continue;
		}
		const String tag = release.get("tag_name", "");
		if (!tag.begins_with("v") || !is_valid_version(tag)) {
			continue;
		}
		const String version = tag.trim_prefix("v");
		const bool prerelease = bool(release.get("prerelease", false)) || is_prerelease(version);
		if (p_stable_only && prerelease) {
			continue;
		}
		if (p_patch_only) {
			int numbers[3];
			String version_prerelease;
			_parse_version(version, numbers, version_prerelease);
			if (numbers[0] != current[0] || numbers[1] != current[1]) {
				continue;
			}
		}
		if (compare_versions(version, p_current) <= 0) {
			continue;
		}
		if (found && compare_versions(version, r_release.version) <= 0) {
			continue;
		}

		found = true;
		r_release = Release();
		r_release.version = version;
		r_release.prerelease = prerelease;
		r_release.page_url = release.get("html_url", "");
		// The release workflow titles releases "Erethea Engine <label>", with
		// the label that the new version shows in its window.
		r_release.label = String(release.get("name", "")).strip_edges().trim_prefix("Erethea Engine").strip_edges();
		if (r_release.label.is_empty() || !r_release.label.begins_with(get_display_version(version))) {
			r_release.label = get_display_version(version);
		}
		const Array assets = release.get("assets", Array());
		for (const Variant &asset_item : assets) {
			if (asset_item.get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary asset = asset_item;
			if (String(asset.get("name", "")) == INSTALLER_ASSET) {
				r_release.installer_url = asset.get("browser_download_url", "");
				r_release.installer_size = asset.get("size", 0);
				const String digest = asset.get("digest", "");
				if (digest.begins_with("sha256:")) {
					r_release.installer_sha256 = digest.trim_prefix("sha256:").to_lower();
				}
				break;
			}
		}
	}
	return found;
}

bool EretheaUpdate::can_install_update() {
#ifdef WINDOWS_ENABLED
	// The installer leaves its uninstaller next to the executable.
	const String dir = OS::get_singleton()->get_executable_path().get_base_dir();
	return !get_current_version().is_empty() && FileAccess::exists(dir.path_join("unins000.exe"));
#else
	return false;
#endif
}

String EretheaUpdate::get_installer_download_path(const String &p_version) {
	return OS::get_singleton()->get_temp_path().path_join("erethea-setup-" + p_version + ".exe");
}

String EretheaUpdate::get_templates_url(const String &p_version) {
	return String(RELEASES_PAGE_URL) + "/download/v" + p_version + "/" + TEMPLATES_ASSET;
}

Error EretheaUpdate::launch_installer(const String &p_path) {
	// Installs over the current installation and starts the editor again
	// (see "update" in erethea/installer/erethea.iss).
	List<String> args;
	args.push_back("/SILENT");
	args.push_back("/SUPPRESSMSGBOXES");
	args.push_back("/NORESTART");
	args.push_back("/CLOSEAPPLICATIONS");
	args.push_back("/update=1");
	// What the installer did, to find out why an update failed.
	args.push_back("/LOG=" + OS::get_singleton()->get_temp_path().path_join("erethea-update.log"));
	return OS::get_singleton()->create_process(p_path, args);
}

String EretheaUpdate::get_request_problem(int p_result, int p_response_code, const String &p_download_folder) {
	switch (p_result) {
		case HTTPRequest::RESULT_SUCCESS: {
			switch (p_response_code) {
				case 403:
				case 429:
					return TTR("GitHub is limiting downloads right now. Try again in a few minutes.");
				case 404:
					return TTR("the file is no longer on GitHub.");
				default:
					return vformat(TTR("GitHub answered with code %d."), p_response_code);
			}
		}
		case HTTPRequest::RESULT_CANT_CONNECT:
		case HTTPRequest::RESULT_CANT_RESOLVE:
		case HTTPRequest::RESULT_CONNECTION_ERROR:
		case HTTPRequest::RESULT_NO_RESPONSE:
			return TTR("no internet connection, or GitHub didn't answer.");
		case HTTPRequest::RESULT_TLS_HANDSHAKE_ERROR:
			return TTR("the secure connection to GitHub failed. Check the computer's date and time, and the antivirus or proxy.");
		case HTTPRequest::RESULT_TIMEOUT:
			return TTR("GitHub took too long to answer.");
		case HTTPRequest::RESULT_DOWNLOAD_FILE_CANT_OPEN:
		case HTTPRequest::RESULT_DOWNLOAD_FILE_WRITE_ERROR:
			return vformat(TTR("couldn't save the file in %s. Is the disk full?"), p_download_folder);
		case HTTPRequest::RESULT_BODY_SIZE_LIMIT_EXCEEDED:
		case HTTPRequest::RESULT_BODY_DECOMPRESS_FAILED:
		case HTTPRequest::RESULT_CHUNKED_BODY_SIZE_MISMATCH:
		case HTTPRequest::RESULT_REDIRECT_LIMIT_REACHED:
			return TTR("the download was cut off.");
		default:
			return vformat(TTR("error %d."), p_result);
	}
}
