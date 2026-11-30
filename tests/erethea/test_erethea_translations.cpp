/**************************************************************************/
/*  test_erethea_translations.cpp                                         */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_erethea_translations)

#ifdef TOOLS_ENABLED

#include "core/string/translation_server.h"
#include "editor/translations/editor_translation.h"

namespace TestEretheaTranslations {

TEST_CASE("[EretheaTranslations] Erethea's texts in Portuguese") {
	TranslationServer *server = TranslationServer::get_singleton();
	const String locale = server->get_locale();

	load_editor_translations("pt_BR");
	server->set_locale("pt_BR");
	// From erethea/translations/editor/pt_BR.po: a text of Erethea, and one the rebrand renamed.
	CHECK(TTR("Undo last answer") == String::utf8("Desfazer última resposta"));
	CHECK(TTR("About Erethea...") == "Sobre a Erethea...");
	// Godot's translations still load.
	CHECK(TTR("Close") == "Fechar");

	server->get_editor_domain()->clear();
	server->get_property_domain()->clear();
	server->set_locale(locale);
	CHECK(TTR("Undo last answer") == "Undo last answer");
}

} // namespace TestEretheaTranslations

#endif // TOOLS_ENABLED
