//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "game/w_script_protection.h"

#include <charconv>

#include <mono/metadata/assembly.h>
#include <urkern/platform.h>

#include "mono_wrappers.h"
#include "script/mono/w_mono_util.h"
#include "util/w_command.h"

namespace wiesel {

#ifdef _WIN32
const char* const kMachineCodeExtension = ".dll";
#else
const char* const kMachineCodeExtension = ".so";
#endif

namespace {

namespace fs = std::filesystem;

// Next to the runtime, see cmake/stage_runtime.cmake.
constexpr const char* kToolsFolder = "export";
constexpr const char* kProtector = "ScriptProtector";

std::string Quoted(const fs::path& path) {
  return "\"" + path.string() + "\"";
}

std::optional<std::vector<char>> ReadBytes(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  return std::vector<char>(std::istreambuf_iterator<char>(file), {});
}

// From memory, since the file may be written again while it is in use.
MonoAssembly* LoadTool(const fs::path& path) {
  std::optional<std::vector<char>> bytes = ReadBytes(path);
  if (!bytes) {
    return nullptr;
  }
  MonoImageOpenStatus status = MONO_IMAGE_OK;
  MonoImage* image = mono_image_open_from_data_with_name(
      bytes->data(), static_cast<uint32_t>(bytes->size()), true, &status, false,
      path.string().c_str());
  return image ? mono_assembly_load_from(image, path.string().c_str(), &status)
               : nullptr;
}

MonoAssembly* s_cecil = nullptr;

// Mono does not look among assemblies that came from memory.
MonoAssembly* FindCecil(MonoAssemblyName* name, char** /*paths*/,
                        void* /*user_data*/) {
  return std::string_view(mono_assembly_name_get_name(name)) == "Mono.Cecil"
             ? s_cecil
             : nullptr;
}

// The method of ScriptProtector.cs that takes its commands. Compiled the first
// time it is needed.
std::expected<MonoMethod*, std::string> FindProtector(const fs::path& tools,
                                                      const fs::path& dir) {
  static MonoMethod* method = nullptr;
  if (method) {
    return method;
  }
  const fs::path cecil = tools / "Mono.Cecil.dll";
  const fs::path dll = dir / (std::string(kProtector) + ".dll");
  DotNetProject project(kProtector);
  project.SetOutputPath(dll.string());
  project.SetSources(
      {(tools / (std::string(kProtector) + ".cs")).string()});
  project.SetReferences({cecil.string()});
  const CompileResult result = project.Build();
  if (!result.success) {
    return std::unexpected("The tool to protect scripts does not compile:\n" +
                           result.output);
  }
  if (!s_cecil) {
    s_cecil = LoadTool(cecil);
    mono_install_assembly_preload_hook(FindCecil, nullptr);
  }
  MonoAssembly* assembly = s_cecil ? LoadTool(dll) : nullptr;
  MonoClass* type =
      assembly ? mono_class_from_name(mono_assembly_get_image(assembly), "",
                                      kProtector)
               : nullptr;
  method = type ? mono_class_get_method_from_name(type, "Run", 1) : nullptr;
  if (!method) {
    return std::unexpected("The tool to protect scripts does not load");
  }
  return method;
}

std::optional<std::string> RunProtector(MonoMethod* method,
                                        const std::vector<std::string>& args) {
  MonoDomain* domain = mono_get_root_domain();
  MonoDomain* previous = mono_domain_get();
  mono_domain_set(domain, true);
  MonoArray* values =
      mono_array_new(domain, mono_get_string_class(), args.size());
  for (size_t i = 0; i < args.size(); i++) {
    mono_array_setref(values, i, mono_string_new(domain, args[i].c_str()));
  }
  void* parameters[] = {values};
  bool failed = false;
  MonoObject* problem = InvokeSafe(method, nullptr, parameters, &failed);
  std::optional<std::string> message;
  if (failed) {
    message = "The tool to protect scripts failed";
  } else if (problem) {
    message = ToString(reinterpret_cast<MonoString*>(problem));
  }
  mono_domain_set(previous, true);
  return message;
}

// How to run the compiler of the target system on this one.
struct Compiler {
  std::string command;
  // For its environment, where it finds the assemblies.
  std::string search_path;
};

// As a program in wine sees a file.
std::string WinePath(const fs::path& path) {
  std::string text = "Z:" + path.string();
  std::ranges::replace(text, '/', '\\');
  return text;
}

Compiler FindCompiler(const fs::path& tools, const fs::path& libraries,
                      const fs::path& dir, bool for_windows) {
#ifdef _WIN32
  return {Quoted(tools / "mono.exe"),
          libraries.string() + ";" + dir.string()};
#else
  if (!for_windows) {
    return {Quoted(tools / "mono"), libraries.string() + ":" + dir.string()};
  }
  // A place of its own, without anything a user has set up in theirs.
  std::string prefix;
  if (!std::getenv("WINEPREFIX")) {
    prefix = "WINEPREFIX=" +
             Quoted(urkern::GetUserCacheDirectory("Wiesel") / "wine") + " ";
  }
  return {prefix +
              "WINEDEBUG=-all WINEDLLOVERRIDES=\"mscoree=;mshtml=;"
              "winemenubuilder.exe=\" wine " +
              Quoted(tools / "mono.exe"),
          WinePath(libraries) + ";" + WinePath(dir)};
#endif
}

std::string InFolder(const fs::path& dir, const std::string& command) {
#ifdef _WIN32
  return "cd /d " + Quoted(dir) + " && " + command;
#else
  return "cd " + Quoted(dir) + " && " + command;
#endif
}

std::string WithSearchPath(const std::string& path,
                           const std::string& command) {
#ifdef _WIN32
  return "set \"MONO_PATH=" + path + "\" && " + command;
#else
  // Single quotes, a backslash means something in double ones.
  return "MONO_PATH='" + path + "' " + command;
#endif
}

std::optional<std::string> FindMissingProgram(bool for_windows) {
  std::vector<std::string> programs = {"clang"};
  if (for_windows) {
    programs.push_back("lld-link");
#ifndef _WIN32
    programs.push_back("wine");
#endif
  }
  for (const std::string& program : programs) {
    if (RunCommand(program + " --version").exit_code != 0) {
      return program;
    }
  }
  return std::nullopt;
}

// "Compiled: 1974/1978", or nothing when it says that of all.
std::optional<std::string> FindSkippedMethods(const std::string& output) {
  constexpr std::string_view kLabel = "Compiled: ";
  const size_t start = output.find(kLabel);
  if (start == std::string::npos) {
    return "Mono compiled nothing:\n" + output;
  }
  std::string_view counts =
      std::string_view(output).substr(start + kLabel.size());
  counts = counts.substr(0, counts.find_first_of("\r\n"));
  const size_t slash = counts.find('/');
  if (slash != std::string_view::npos &&
      counts.substr(0, slash) == counts.substr(slash + 1)) {
    return std::nullopt;
  }
  return "Mono could not compile all methods (" + std::string(counts) +
         "):\n" + output;
}

}  // namespace

bool AllowOtherProcessors(std::string& assembly) {
  // Everything up to SSE4.2. The next one is SSE4a, which only AMD has.
  constexpr uint32_t kCommon = 0x3f;
  // Where the features are in the numbers that follow the addresses in Mono's
  // MonoAotFileInfo.
  constexpr int kIndex = 7;

  size_t at = assembly.find("mono_aot_file_info:");
  at = at == std::string::npos ? at : assembly.find(".quad", at);
  at = at == std::string::npos ? at : assembly.find(".long", at);
  if (at == std::string::npos) {
    return false;
  }
  at = assembly.find_first_of("0123456789", at);
  const size_t line_end = std::min(assembly.find('\n', at), assembly.size());
  for (int i = 0; i < kIndex; i++) {
    at = assembly.find(',', at);
    if (at >= line_end) {
      return false;
    }
    at++;
  }
  const size_t end = std::min(assembly.find(',', at), line_end);
  uint32_t features = 0;
  const auto [last, error] = std::from_chars(
      assembly.data() + at, assembly.data() + end, features);
  // Every processor this runs on has the first ones.
  if (error != std::errc() || (features & kCommon) != kCommon ||
      features > 0xff) {
    return false;
  }
  assembly.replace(at, last - (assembly.data() + at),
                   std::to_string(features & kCommon));
  return true;
}

std::expected<ProtectedScripts, std::string> ProtectScripts(
    const fs::path& build_dir, const fs::path& runtime_dir) {
#ifdef __APPLE__
  return std::unexpected("Scripts cannot be protected on macOS yet");
#endif
  const fs::path tools = fs::absolute(runtime_dir) / kToolsFolder;
  const bool for_windows =
      fs::exists(runtime_dir / "wiesel-runtime.exe");
  if (!fs::exists(tools / "Mono.Cecil.dll") ||
      !fs::exists(tools / (for_windows ? "mono.exe" : "mono"))) {
    return std::unexpected("The runtime in '" + runtime_dir.string() +
                           "' comes without the tools to protect scripts");
  }
#ifdef _WIN32
  if (!for_windows) {
    return std::unexpected(
        "Scripts for other systems cannot be protected on Windows");
  }
#endif
  if (std::optional<std::string> program = FindMissingProgram(for_windows)) {
    return std::unexpected("Protecting the scripts needs the program '" +
                           *program + "', which is not installed");
  }
  std::expected<MonoMethod*, std::string> protector =
      FindProtector(tools, build_dir / "tools");
  if (!protector) {
    return std::unexpected(protector.error());
  }

  const fs::path dir = fs::absolute(build_dir) / "protected";
  fs::remove_all(dir);
  fs::create_directories(dir);
  ProtectedScripts scripts{
      .app = dir / "App.dll",
      .machine_code = dir / (for_windows ? "App.dll.dll" : "App.dll.so"),
      .names = dir / "names.txt"};
  fs::copy_file(build_dir / "App.dll", scripts.app);
  fs::copy_file(build_dir / "Core.dll", dir / "Core.dll");

  const fs::path libraries =
      fs::canonical(runtime_dir) / "mono/lib/mono/4.5";
  if (std::optional<std::string> problem = RunProtector(
          *protector,
          {"protect", scripts.app.string(), scripts.names.string(),
           libraries.string(), (libraries / "Facades").string(),
           dir.string()})) {
    return std::unexpected(*problem);
  }

  const Compiler compiler =
      FindCompiler(tools, libraries, dir, for_windows);
  const CommandResult compiled = RunCommand(InFolder(
      dir, WithSearchPath(compiler.search_path,
                          compiler.command +
                              " --aot=hybrid,asmonly,print-skipped,"
                              "outfile=App.s App.dll")));
  if (std::optional<std::string> problem =
          FindSkippedMethods(compiled.output)) {
    return std::unexpected(*problem);
  }

  std::optional<std::vector<char>> source = ReadBytes(dir / "App.s");
  std::string assembly =
      source ? std::string(source->begin(), source->end()) : "";
  if (!AllowOtherProcessors(assembly)) {
    return std::unexpected(
        "The machine code of the scripts is not as expected");
  }
  std::ofstream(dir / "App.s", std::ios::binary) << assembly;

  const std::string code = scripts.machine_code.filename().string();
  std::vector<std::string> steps;
  if (for_windows) {
    steps = {
        "clang --target=x86_64-pc-windows-msvc -c -x assembler App.s -o App.o",
        "lld-link /dll /noentry /machine:x64 /nologo /noimplib "
        "/export:mono_aot_file_info,DATA /out:" +
            code + " App.o"};
  } else {
    steps = {"clang -c -x assembler App.s -o App.o",
             "clang -shared -nostdlib -s App.o -o " + code};
  }
  for (const std::string& step : steps) {
    const CommandResult result = RunCommand(InFolder(dir, step));
    if (result.exit_code != 0) {
      return std::unexpected("The machine code of the scripts was not made:\n" +
                             step + "\n" + result.output);
    }
  }

  // Last, the compiler needs what this removes.
  if (std::optional<std::string> problem =
          RunProtector(*protector, {"strip", scripts.app.string()})) {
    return std::unexpected(*problem);
  }

  std::string first_line;
  std::getline(std::ifstream(scripts.names), first_line);
  scripts.build = first_line.substr(first_line.rfind(' ') + 1);
  return scripts;
}

}  // namespace wiesel
