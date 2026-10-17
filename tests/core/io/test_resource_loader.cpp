/**************************************************************************/
/*  test_resource_loader.cpp                                              */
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

TEST_FORCE_LINK(test_resource_loader)

#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "core/os/thread.h"

namespace TestResourceLoader {

// Loading an "outer" resource loads a few "inner" ones from the loading thread, like a script that preloads other resources.
class NestingLoader : public ResourceFormatLoader {
	GDSOFTCLASS(NestingLoader, ResourceFormatLoader);

public:
	static constexpr int INNER_COUNT = 4;
	static inline int inner_delay_usec = 0;

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) override {
		Ref<Resource> res;
		res.instantiate();
		const String name = p_path.get_file().get_basename();
		if (name.begins_with("inner") && inner_delay_usec > 0) {
			OS::get_singleton()->delay_usec(inner_delay_usec);
		}
		if (name.begins_with("outer")) {
			for (int i = 0; i < INNER_COUNT; i++) {
				res->set_meta(vformat("inner_%d", i), ResourceLoader::load(p_path.get_base_dir().path_join(vformat("inner_%s_%d.loadtokentest", name, i))));
			}
		}
		if (r_error) {
			*r_error = OK;
		}
		return res;
	}

	virtual void get_recognized_extensions(List<String> *p_extensions) const override {
		p_extensions->push_back("loadtokentest");
	}

	virtual bool handles_type(const String &p_type) const override {
		return p_type == "Resource";
	}

	virtual String get_resource_type(const String &p_path) const override {
		return p_path.get_extension() == "loadtokentest" ? "Resource" : "";
	}
};

static void count_load_token(Object *p_object, void *p_count) {
	if (dynamic_cast<ResourceLoader::LoadToken *>(p_object)) {
		(*(int *)p_count)++;
	}
}

static int live_load_tokens() {
	int count = 0;
	ObjectDB::debug_objects(count_load_token, &count);
	return count;
}

// The last reference to a token can be dropped by a pool task that finishes after the loads were collected: give those time.
static int wait_for_load_tokens(int p_expected) {
	int tokens = live_load_tokens();
	for (int waited_ms = 0; tokens > p_expected && waited_ms < 5000; waited_ms++) {
		OS::get_singleton()->delay_usec(1000);
		tokens = live_load_tokens();
	}
	return tokens;
}

static constexpr int OUTER_COUNT = 25;

// A user thread that requests each outer resource and collects it right away.
static void request_and_collect(void *p_loaded) {
	for (int i = 0; i < OUTER_COUNT; i++) {
		const String path = vformat("res://load_token_test/outer_%d.loadtokentest", i);
		if (ResourceLoader::load_threaded_request(path, "", i % 2 == 1) != OK) {
			continue;
		}
		Ref<Resource> res = ResourceLoader::load_threaded_get(path);
		if (res.is_valid() && res->has_meta(vformat("inner_%d", NestingLoader::INNER_COUNT - 1))) {
			(*(int *)p_loaded)++;
		}
	}
}

TEST_CASE("[ResourceLoader] Threaded loads with nested loads release every LoadToken") {
	Ref<NestingLoader> loader;
	loader.instantiate();
	ResourceLoader::add_resource_format_loader(loader, true);
	const int tokens_before = live_load_tokens();

	int loaded = 0;
	Thread thread;
	thread.start(request_and_collect, &loaded);
	thread.wait_to_finish();
	CHECK_MESSAGE(loaded == OUTER_COUNT, "Every threaded request should load, with its nested loads.");

	const int tokens_after = wait_for_load_tokens(tokens_before);
	CHECK_MESSAGE(tokens_after == tokens_before, vformat("%d LoadTokens were never freed.", tokens_after - tokens_before));

	ResourceLoader::remove_resource_format_loader(loader);
}

TEST_CASE("[ResourceLoader] Clearing the load tasks while threaded loads run frees every LoadToken") {
	Ref<NestingLoader> loader;
	loader.instantiate();
	ResourceLoader::add_resource_format_loader(loader, true);
	NestingLoader::inner_delay_usec = 20000;
	const int tokens_before = live_load_tokens();

	for (int i = 0; i < 4; i++) {
		CHECK(ResourceLoader::load_threaded_request(vformat("res://load_token_test/outer_cleared_%d.loadtokentest", i), "", i % 2 == 1) == OK);
	}
	OS::get_singleton()->delay_usec(30000); // Into the nested loads.

	// What the engine does at exit. It must not free a task some thread is still in, nor leave a token behind.
	ERR_PRINT_OFF;
	ResourceLoader::clear_thread_load_tasks();
	ERR_PRINT_ON;

	const int tokens_after = wait_for_load_tokens(tokens_before);
	CHECK_MESSAGE(tokens_after == tokens_before, vformat("%d LoadTokens were never freed.", tokens_after - tokens_before));

	NestingLoader::inner_delay_usec = 0;
	ResourceLoader::remove_resource_format_loader(loader);
}

} // namespace TestResourceLoader
