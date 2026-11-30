/**************************************************************************/
/*  erethea_update.h                                                      */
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

#pragma once

#include "core/string/ustring.h"
#include "core/variant/array.h"

// Erethea: Updates of the editor, from the releases of the Erethea repository
// on GitHub.
//
// A release is tagged "v<version>" and carries the Windows installer as an
// asset. The version follows the Godot version Erethea is based on, with a
// counter of Erethea's own releases: "v4.8.0-beta.2" is the second release
// based on Godot 4.8 beta, and "v4.8.0" would be based on Godot 4.8. People
// only see the short name ("4.8 beta") with the date and the commit of the
// build; the counter is for the tags and for comparing versions. Release
// builds are made with BUILD_NAME=erethea-<version>, which is how the editor
// knows its own version. Development builds have another build name and never
// offer updates.

class EretheaUpdate {
public:
	static constexpr const char *RELEASES_URL = "https://api.github.com/repos/kaikyolf29-hub/-Erethea-Engine/releases?per_page=30";
	static constexpr const char *RELEASES_PAGE_URL = "https://github.com/kaikyolf29-hub/-Erethea-Engine/releases";
	static constexpr const char *INSTALLER_ASSET = "erethea-setup-x86_64.exe";
	// Export templates built with Erethea's modules, in each release.
	static constexpr const char *TEMPLATES_ASSET = "erethea-export-templates.tpz";

	struct Release {
		String version;
		String page_url;
		String installer_url;
		String installer_sha256; // Empty when GitHub didn't give it.
		int64_t installer_size = 0; // In bytes, 0 when GitHub didn't give it.
		String label; // What people see, like "4.8 beta · 2026-11-28 · 0415c19f9".
		bool prerelease = false;
	};

	// Version of this build, or an empty string for a development build.
	static String get_current_version();
	static String get_version_from_build_name(const String &p_build_name);

	// The short name of a version, what people see: "4.8 beta" for
	// "4.8.0-beta.2", "4.8" for "4.8.0", "4.8.1" for "4.8.1".
	static String get_display_version(const String &p_version);

	// What the editor shows people: "Erethea 4.8 beta · 2026-11-28 · 0415c19f9",
	// with the date and the commit the build was made from, which tell two
	// builds of the same version apart. Godot's own version ("4.8.beta")
	// doesn't change, for compatibility.
	static String get_current_version_label();
	static String get_version_label(const String &p_version, uint64_t p_commit_time, const String &p_commit_hash);

	// Returns < 0, 0 or > 0, like strcmp(). Prereleases ("1.0.0-beta.2") come
	// before the release ("1.0.0"). Returns 0 for versions that can't be read.
	static int compare_versions(const String &p_a, const String &p_b);
	static bool is_valid_version(const String &p_version);
	static bool is_prerelease(const String &p_version);

	// Picks the newest release that is newer than p_current, from the JSON
	// array returned by RELEASES_URL. p_patch_only keeps the major and minor
	// version of p_current.
	static bool find_newer_release(const Array &p_releases, const String &p_current, bool p_stable_only, bool p_patch_only, Release &r_release);

	// Whether releases with a dash ("0.3.0-beta.1") are skipped. They are when
	// the update mode only wants stable versions, unless the editor setting
	// "erethea/update/prereleases" asks for them too.
	static bool is_stable_only(bool p_stable_mode, bool p_include_prereleases);

	// True when this editor was installed by the Erethea installer on Windows,
	// so that an update can be installed over it.
	static bool can_install_update();
	static String get_installer_download_path(const String &p_version);
	// Where the export templates of a version are: its GitHub release. The
	// export template manager downloads them from there.
	static String get_templates_url(const String &p_version);
	static Error launch_installer(const String &p_path);

	// Why a request to GitHub failed, in words for people, from the result
	// of an HTTPRequest (HTTPRequest::Result) and the response code.
	static String get_request_problem(int p_result, int p_response_code, const String &p_download_folder = String());
};
