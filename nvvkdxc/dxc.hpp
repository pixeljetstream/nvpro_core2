/*
 * Copyright (c) 2022-2025, NVIDIA CORPORATION.  All rights reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * SPDX-FileCopyrightText: Copyright (c) 2022-2025, NVIDIA CORPORATION.
 * SPDX-License-Identifier: Apache-2.0
 */

/*-------------------------------------------------------------------------------------------------
# class nvvkdxc::HlslCompiler

>  This class is a wrapper around the dxc compiler to help compiling HLSL to Spir-V

-------------------------------------------------------------------------------------------------*/

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <span>

#include <fmt/xchar.h>
#include <fmt/format.h>
#include <vulkan/vulkan_core.h>

namespace nvvkdxc {

struct DxcCompilerImpl;

class DxcCompiler
{
public:
  struct CompilerOptions
  {
    uint32_t                  shaderModelMajor = 6;
    uint32_t                  shaderModelMinor = 0;
    std::vector<std::wstring> args;

    template <typename T>
    void appendDefine(std::wstring name, T value)
    {
      args.push_back(fmt::format(L"-D{}={}", name, value));
    }
  };

  struct CompileResult
  {
    std::vector<uint32_t> spirv;
    std::string           error;
  };

  ~DxcCompiler()
  {
    if(m_impl)
    {
      deinit();
    }
  }

  bool init();
  void deinit();

  // Adds a path to the include paths.
  void                                addSearchPaths(const std::vector<std::filesystem::path>& paths);
  std::vector<std::filesystem::path>& searchPaths() { return m_searchPaths; }
  void                                clearSearchPaths();

  // Accesses the Shaderc compile options. You can use this for preprocessor macros,
  // for instance; see the code sample.
  CompilerOptions& options() { return m_compilerOptions; }
  void             clearOptions() { m_compilerOptions = CompilerOptions(); }

  // Compiles a GLSL shader to SPIR-V. The file is found using the given
  // filename and include paths. `shaderKind` must be the correct type
  // of shader.
  // The output is a full SpvCompilationResult object. You can use the
  // getSpirv* helpers below to access it easily.
  CompileResult compileFile(const std::filesystem::path& filename,
                            const std::wstring&          entryName,
                            VkShaderStageFlagBits        shader,

                            CompilerOptions* overrideOptions = nullptr);


  static VkShaderModuleCreateInfo makeShaderModuleCreateInfo(const CompileResult& compResult, VkShaderModuleCreateFlags flags = 0)
  {
    VkShaderModuleCreateInfo createInfo = {
        .sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .flags    = flags,
        .codeSize = compResult.spirv.size() * sizeof(uint32_t),
        .pCode    = compResult.spirv.data(),
    };

    return createInfo;
  }

  static bool isValid(const CompileResult& compResult) { return compResult.spirv.size() != 0; }


  // The compile callback is called on every successful compilation with the
  // input file and its SPIR-V result. You can use this, for instance,
  // to register shaders with Nsight Aftermath.
  void setCompileCallback(std::function<void(const std::filesystem::path& sourceFile, const uint32_t* spirvCode, size_t spirvSize)> callback)
  {
    m_callback = callback;
  }

  // Sets the most typical compilation target.
  void defaultTarget() { m_compilerOptions.args.push_back(L"-fspv-target-env=vulkan1.1"); }

  // Sets the most typical compilation options. Note that without this, the
  // compiler options are very minimal.
  void defaultOptions()
  {
    m_compilerOptions.args.push_back(L"-spirv");
    // debug info
    m_compilerOptions.args.push_back(L"-Zi");
    //m_compilerOptions.other.push_back("-fspv-extension=KHR");
  }

private:
  DxcCompilerImpl* m_impl = nullptr;

  CompilerOptions                    m_compilerOptions;
  std::vector<std::filesystem::path> m_searchPaths{};
  std::vector<std::wstring>          m_includeArgs{};

  std::function<void(const std::filesystem::path& sourceFile, const uint32_t* spirvCode, size_t spirvSize)> m_callback;
};


}  // namespace nvvkdxc
