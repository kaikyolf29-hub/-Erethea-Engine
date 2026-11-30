/**************************************************************************/
/*  test_erethea_raytracing.h                                             */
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

#include "../erethea_contact_shadows.h"
#include "../erethea_ray_traced_reflections.h"
#include "../erethea_ray_traced_shadows.h"
#include "../erethea_reflections.h"
#include "../erethea_scene_effects.h"

#include "core/config/project_settings.h"
#include "scene/resources/environment.h"
#include "tests/test_macros.h"

namespace TestEretheaRayTracing {

TEST_CASE("[Modules][EretheaRayTracing] Ray traced shadows defaults and ranges") {
	Ref<EretheaRayTracedShadows> shadows;
	shadows.instantiate();

	SUBCASE("Defaults: a sun-sized light, a few rays, 100 m around the camera") {
		CHECK(shadows->get_max_distance() == doctest::Approx(100.0));
		CHECK(shadows->get_light_size() == doctest::Approx(0.5));
		CHECK(shadows->get_samples() == 4);
		CHECK(shadows->get_normal_bias() == doctest::Approx(0.02));
		// It reads the resolved depth, before the opaque pass.
		CHECK(shadows->get_access_resolved_depth());
	}

	SUBCASE("Values are kept in their ranges") {
		shadows->set_max_distance(0.0);
		CHECK(shadows->get_max_distance() == doctest::Approx(1.0));
		shadows->set_light_size(-1.0);
		CHECK(shadows->get_light_size() == doctest::Approx(0.0));
		shadows->set_light_size(45.0);
		CHECK(shadows->get_light_size() == doctest::Approx(10.0));
		shadows->set_samples(0);
		CHECK(shadows->get_samples() == 1);
		shadows->set_samples(100);
		CHECK(shadows->get_samples() == EretheaRayTracedShadows::MAX_SAMPLES);
		shadows->set_normal_bias(2.0);
		CHECK(shadows->get_normal_bias() == doctest::Approx(0.5));
	}
}

TEST_CASE("[Modules][EretheaRayTracing] Contact shadows defaults and ranges") {
	Ref<EretheaContactShadows> contact;
	contact.instantiate();

	SUBCASE("Defaults: short rays, a few steps") {
		CHECK(contact->get_length() == doctest::Approx(0.5));
		CHECK(contact->get_thickness() == doctest::Approx(0.2));
		CHECK(contact->get_steps() == 16);
		CHECK(contact->get_normal_bias() == doctest::Approx(0.01));
		// It reads the resolved depth, before the opaque pass.
		CHECK(contact->get_access_resolved_depth());
	}

	SUBCASE("Values are kept in their ranges") {
		contact->set_length(0.0);
		CHECK(contact->get_length() == doctest::Approx(0.01));
		contact->set_thickness(-1.0);
		CHECK(contact->get_thickness() == doctest::Approx(0.01));
		contact->set_steps(1);
		CHECK(contact->get_steps() == 4);
		contact->set_steps(1000);
		CHECK(contact->get_steps() == EretheaContactShadows::MAX_STEPS);
		contact->set_normal_bias(2.0);
		CHECK(contact->get_normal_bias() == doctest::Approx(0.5));
	}
}

TEST_CASE("[Modules][EretheaRayTracing] Ray traced sun shadows added to the scenes") {
	EretheaRayTracedShadows::register_project_settings();
	const String setting = EretheaRayTracedShadows::SUN_SHADOWS_SETTING;
	CHECK(ProjectSettings::get_singleton()->has_setting(setting));
	CHECK(int(ProjectSettings::get_singleton()->property_get_revert(setting)) == EretheaRayTracedShadows::SUN_SHADOWS_AUTOMATIC);

	SUBCASE("Never without ray tracing") {
		for (int mode = EretheaRayTracedShadows::SUN_SHADOWS_DISABLED; mode <= EretheaRayTracedShadows::SUN_SHADOWS_ENABLED; mode++) {
			CHECK_FALSE(EretheaRayTracedShadows::is_added_to_scenes(mode, false, true));
		}
	}

	SUBCASE("Automatic follows the Automatic quality preset") {
		// Projects from Godot keep the quality preset off, so nothing changes.
		CHECK_FALSE(EretheaRayTracedShadows::is_added_to_scenes(EretheaRayTracedShadows::SUN_SHADOWS_AUTOMATIC, true, false));
		CHECK(EretheaRayTracedShadows::is_added_to_scenes(EretheaRayTracedShadows::SUN_SHADOWS_AUTOMATIC, true, true));
	}

	SUBCASE("The project can lock it") {
		CHECK_FALSE(EretheaRayTracedShadows::is_added_to_scenes(EretheaRayTracedShadows::SUN_SHADOWS_DISABLED, true, true));
		CHECK(EretheaRayTracedShadows::is_added_to_scenes(EretheaRayTracedShadows::SUN_SHADOWS_ENABLED, true, false));
	}
}

TEST_CASE("[Modules][EretheaRayTracing] Contact shadows added by the project setting") {
	using CS = EretheaContactShadows;
	SUBCASE("Only with Forward+") {
		for (int mode = CS::SUN_DISABLED; mode <= CS::SUN_ENABLED; mode++) {
			CHECK_FALSE(CS::is_added_to_scenes(mode, false, EretheaSceneEffects::QUALITY_BALANCED));
		}
	}

	SUBCASE("Automatic follows the Automatic quality preset, on discrete graphics cards") {
		// Projects from Godot keep the quality preset off, so nothing changes.
		CHECK_FALSE(CS::is_added_to_scenes(CS::SUN_AUTOMATIC, true, EretheaSceneEffects::QUALITY_UNKNOWN));
		CHECK_FALSE(CS::is_added_to_scenes(CS::SUN_AUTOMATIC, true, EretheaSceneEffects::QUALITY_LOW));
		// The RX 580.
		CHECK(CS::is_added_to_scenes(CS::SUN_AUTOMATIC, true, EretheaSceneEffects::QUALITY_BALANCED));
		// With ray tracing, the effect steps aside where the ray traced shadows run.
		CHECK(CS::is_added_to_scenes(CS::SUN_AUTOMATIC, true, EretheaSceneEffects::QUALITY_CINEMATIC));
	}

	SUBCASE("The project can lock it") {
		CHECK_FALSE(CS::is_added_to_scenes(CS::SUN_DISABLED, true, EretheaSceneEffects::QUALITY_BALANCED));
		CHECK(CS::is_added_to_scenes(CS::SUN_ENABLED, true, EretheaSceneEffects::QUALITY_UNKNOWN));
	}
}

TEST_CASE("[Modules][EretheaRayTracing] Reflections chosen by the project setting") {
	using R = EretheaReflections;
	const int unknown = EretheaSceneEffects::QUALITY_UNKNOWN;

	SUBCASE("Default: Automatic") {
		CHECK(int(ProjectSettings::get_singleton()->get_setting_with_override(R::MODE_SETTING)) == R::MODE_AUTOMATIC);
	}

	SUBCASE("Automatic: both on discrete graphics cards, nothing on integrated ones") {
		for (int preset : { int(EretheaSceneEffects::QUALITY_BALANCED), int(EretheaSceneEffects::QUALITY_CINEMATIC) }) {
			const R::Choice choice = R::get_choice(R::MODE_AUTOMATIC, true, preset);
			CHECK(choice.screen_space);
			CHECK(choice.sdfgi);
		}
		for (int preset : { int(EretheaSceneEffects::QUALITY_LOW), unknown }) {
			const R::Choice choice = R::get_choice(R::MODE_AUTOMATIC, true, preset);
			CHECK_FALSE(choice.screen_space);
			CHECK_FALSE(choice.sdfgi);
		}
	}

	SUBCASE("The other modes, on every graphics card") {
		R::Choice choice = R::get_choice(R::MODE_SCREEN_SPACE, true, unknown);
		CHECK(choice.screen_space);
		CHECK_FALSE(choice.sdfgi);
		choice = R::get_choice(R::MODE_SCREEN_SPACE_AND_SDFGI, true, EretheaSceneEffects::QUALITY_LOW);
		CHECK(choice.screen_space);
		CHECK(choice.sdfgi);
		choice = R::get_choice(R::MODE_DISABLED, true, EretheaSceneEffects::QUALITY_CINEMATIC);
		CHECK_FALSE(choice.screen_space);
		CHECK_FALSE(choice.sdfgi);
	}

	SUBCASE("Nothing outside Forward+") {
		const R::Choice choice = R::get_choice(R::MODE_SCREEN_SPACE_AND_SDFGI, false, EretheaSceneEffects::QUALITY_CINEMATIC);
		CHECK_FALSE(choice.screen_space);
		CHECK_FALSE(choice.sdfgi);
	}
}

TEST_CASE("[Modules][EretheaRayTracing] Reflections turned on in an environment") {
	using R = EretheaReflections;
	R::Choice both;
	both.screen_space = true;
	both.sdfgi = true;
	Ref<Environment> environment;
	environment.instantiate();

	SUBCASE("Both turned on") {
		CHECK(R::apply(environment.ptr(), both, false));
		CHECK(environment->is_ssr_enabled());
		CHECK(environment->is_sdfgi_enabled());
		// Nothing left to change.
		CHECK_FALSE(R::apply(environment.ptr(), both, false));
	}

	SUBCASE("No SDFGI where the scene has its own global illumination") {
		CHECK(R::apply(environment.ptr(), both, true));
		CHECK(environment->is_ssr_enabled());
		CHECK_FALSE(environment->is_sdfgi_enabled());
	}

	SUBCASE("The environment's own values are kept") {
		environment->set_ssr_enabled(true);
		environment->set_ssr_max_steps(32);
		R::Choice screen_space;
		screen_space.screen_space = true;
		CHECK_FALSE(R::apply(environment.ptr(), screen_space, false));
		CHECK(environment->get_ssr_max_steps() == 32);
		CHECK_FALSE(environment->is_sdfgi_enabled());
	}
}

TEST_CASE("[Modules][EretheaRayTracing] Ray traced reflections added by the project setting") {
	using RTR = EretheaRayTracedReflections;
	Ref<RTR> reflections;
	reflections.instantiate();
	CHECK(reflections->get_max_distance() == doctest::Approx(100.0));
	reflections->set_max_distance(0.0);
	CHECK(reflections->get_max_distance() == doctest::Approx(1.0));
	// It reads the normals and roughness of the depth pre-pass.
	CHECK(reflections->get_needs_normal_roughness());

	CHECK(int(ProjectSettings::get_singleton()->get_setting_with_override(RTR::SETTING)) == RTR::MODE_AUTOMATIC);
	// Never without ray tracing.
	CHECK_FALSE(RTR::is_added_to_scenes(RTR::MODE_ENABLED, false, true));
	CHECK_FALSE(RTR::is_added_to_scenes(RTR::MODE_AUTOMATIC, false, true));
	// "Automatic" only where the quality preset picks "Cinematic".
	CHECK(RTR::is_added_to_scenes(RTR::MODE_AUTOMATIC, true, true));
	CHECK_FALSE(RTR::is_added_to_scenes(RTR::MODE_AUTOMATIC, true, false));
	CHECK(RTR::is_added_to_scenes(RTR::MODE_ENABLED, true, false));
	CHECK_FALSE(RTR::is_added_to_scenes(RTR::MODE_DISABLED, true, true));
}

} // namespace TestEretheaRayTracing
