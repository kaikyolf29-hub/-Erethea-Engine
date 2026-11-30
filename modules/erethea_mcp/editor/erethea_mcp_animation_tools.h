/**************************************************************************/
/*  erethea_mcp_animation_tools.h                                         */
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

#include "../erethea_mcp_protocol.h"

#include "core/object/object_id.h"
#include "core/templates/local_vector.h"
#include "scene/resources/animation.h"

// The MCP tools for character animation: create_animation makes an animation
// from a few key poses, and AnimationPose shows it on the character for the
// screenshots of take_screenshot.
namespace EretheaMcpAnimationTools {

EretheaMcpToolResult create_animation(const Dictionary &p_arguments);

// An animation put on the skeleton of a character of the scene being edited,
// at chosen times, and the skeleton's own pose put back afterwards.
class AnimationPose {
	ObjectID skeleton;
	Ref<Animation> animation;
	// The bone that each track of the animation moves, or -1.
	LocalVector<int> track_bones;
	struct BonePose {
		Vector3 position;
		Quaternion rotation;
		Vector3 scale;
	};
	LocalVector<BonePose> saved;
	String description;
	// The character's axes in the world.
	Vector3 front;
	Vector3 left;
	Vector3 up;
	// A camera that sees the whole character, three-quarters from its front.
	Vector3 framing_position;
	Vector3 framing_target;

	void _put_back();

public:
	// p_character: the node path of the character; p_animation: the name of an
	// animation of its AnimationPlayer, or an animation file (.tres, .res).
	bool setup(const Variant &p_character, const Variant &p_animation, String &r_error);
	bool is_set() const { return skeleton.is_valid(); }
	double get_length() const;
	void apply(double p_time);
	// Puts the framing camera where it sees the character in all these poses.
	void frame(const LocalVector<double> &p_times);
	void restore();
	String get_description() const { return description; }
	Vector3 get_framing_position() const { return framing_position; }
	Vector3 get_framing_target() const { return framing_target; }
};

} // namespace EretheaMcpAnimationTools
