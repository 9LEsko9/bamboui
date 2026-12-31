// Copyright 2026 BamboUI Contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// SPDX-License-Identifier: Apache-2.0

// BamboUI · devtools
//
// This is the inspector window: a separate process, born from the app that
// wants to be inspected, built with the same framework and theme as any other
// BamboUI app. It receives only what the core publishes — the laid-out tree and
// log lines — over the port the app passes on its command line.

#include "client.hpp"
#include "view.hpp"

#include <bamboo/bamboo.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    int port = 0;
    const char* token = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], "--port=", 7) == 0) {
            port = std::atoi(argv[i] + 7);
        } else if (std::strncmp(argv[i], "--token=", 8) == 0) {
            token = argv[i] + 8;
        }
    }
    if (port <= 0 || token == nullptr || *token == '\0') {
        std::fprintf(stderr, "bamboo_devtools: --port=<n> and --token=<value> are required\n");
        return 2;
    }

    devtools_app::client().connect(port, token);

    bamboo::WindowOptions options;
    options.title = "BamboUI · devtools";
    options.width = 1180;
    options.height = 720;

    const int code = bamboo::App::run(options, bamboo::Theme::dark(), devtools_app::view);
    devtools_app::client().stop();
    return code;
}
