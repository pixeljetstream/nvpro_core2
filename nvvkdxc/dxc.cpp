/*
 * Copyright (c) 2023-2025, NVIDIA CORPORATION.  All rights reserved.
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
 * SPDX-FileCopyrightText: Copyright (c) 2023-2025, NVIDIA CORPORATION.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <volk.h>
#include <nvutils/logger.hpp>
#include <nvutils/file_operations.hpp>
#include <nvvk/check_error.hpp>
#include <nvutils/spirv.hpp>
#include <unordered_set>
#include <cassert>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN  // Exclude rarely-used stuff from Windows headers.
#endif

#include <windows.h>
#include <wrl.h>

#endif

#include <dxc/dxcapi.h>

#include "dxc.hpp"

namespace nvvkdxc {

using namespace Microsoft::WRL;

struct DxcCompilerImpl
{
  ComPtr<IDxcLibrary>        library;
  ComPtr<IDxcCompiler3>      compiler;
  ComPtr<IDxcUtils>          utils;
  ComPtr<IDxcIncludeHandler> includeHandler;
};


bool DxcCompiler::init()
{
  assert(!m_impl);

  m_impl = new DxcCompilerImpl;

  HRESULT hres = DxcCreateInstance(CLSID_DxcLibrary, IID_PPV_ARGS(&m_impl->library));
  if(FAILED(hres))
  {
    delete m_impl;
    m_impl = nullptr;
    return false;
  }

  // Initialize DXC compiler
  hres = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&m_impl->compiler));
  if(FAILED(hres))
  {
    delete m_impl;
    m_impl = nullptr;
    return false;
  }

  // Initialize DXC utility
  hres = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&m_impl->utils));
  if(FAILED(hres))
  {
    delete m_impl;
    m_impl = nullptr;
    return false;
  }

  // Initialize DXC utility
  hres = m_impl->utils->CreateDefaultIncludeHandler(&m_impl->includeHandler);
  if(FAILED(hres))
  {
    delete m_impl;
    m_impl = nullptr;
    return false;
  }

  return true;
}

void DxcCompiler::deinit()
{
  if(m_impl)
  {
    delete m_impl;
    m_impl = nullptr;
  }
}

void DxcCompiler::addSearchPaths(const std::vector<std::filesystem::path>& paths)
{
  m_searchPaths.insert(m_searchPaths.end(), paths.begin(), paths.end());

  for(auto& path : m_searchPaths)
  {
    m_includeArgs.push_back(L"-I");
    m_includeArgs.push_back(path.generic_wstring());
  }
}

void DxcCompiler::clearSearchPaths()
{
  m_searchPaths.clear();
  m_includeArgs.clear();
}

DxcCompiler::CompileResult DxcCompiler::compileFile(const std::filesystem::path& filename,
                                                    const std::wstring&          entryName,
                                                    VkShaderStageFlagBits        shader,
                                                    CompilerOptions*             overrideOptions /*= nullptr*/)
{
  CompilerOptions* options = overrideOptions ? overrideOptions : &m_compilerOptions;

  const wchar_t* shaderProfile;
  switch(shader)
  {
    case VK_SHADER_STAGE_VERTEX_BIT:
      shaderProfile = L"vs";
      break;
    case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:
      shaderProfile = L"hs";
      break;
    case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT:
      shaderProfile = L"ds";
      break;
    case VK_SHADER_STAGE_GEOMETRY_BIT:
      shaderProfile = L"gs";
      break;
    case VK_SHADER_STAGE_FRAGMENT_BIT:
      shaderProfile = L"ps";
      break;
    case VK_SHADER_STAGE_COMPUTE_BIT:
      shaderProfile = L"cs";
      break;
    case VK_SHADER_STAGE_RAYGEN_BIT_KHR:
      shaderProfile = L"lib";
      break;
    case VK_SHADER_STAGE_ANY_HIT_BIT_KHR:
      shaderProfile = L"lib";
      break;
    case VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR:
      shaderProfile = L"lib";
      break;
    case VK_SHADER_STAGE_MISS_BIT_KHR:
      shaderProfile = L"lib";
      break;
    case VK_SHADER_STAGE_INTERSECTION_BIT_KHR:
      shaderProfile = L"lib";
      break;
    case VK_SHADER_STAGE_CALLABLE_BIT_KHR:
      shaderProfile = L"lib";
      break;
    case VK_SHADER_STAGE_TASK_BIT_EXT:
      shaderProfile = L"as";
      break;
    case VK_SHADER_STAGE_MESH_BIT_EXT:
      shaderProfile = L"ms";
      break;
    default:
      return {};
      break;
  }


  assert(m_impl);

  DxcCompiler::CompileResult compileResult;

  std::vector<const wchar_t*> arguments;

  // search in directories
  std::filesystem::path fileFound = nvutils::findFile(filename, m_searchPaths, false);
  if(fileFound.empty())
  {
    compileResult.error = "file not found";
    return compileResult;
  }

  std::wstring fileFoundStr = fileFound.generic_wstring();

  arguments.push_back(fileFoundStr.c_str());

  // profile entry
  arguments.push_back(L"-E");
  arguments.push_back(entryName.data());

  // profile target
  std::wstring targetProfile = fmt::format(L"{}_{}_{}", shaderProfile, options->shaderModelMajor, options->shaderModelMinor);
  arguments.push_back(L"-T");
  arguments.push_back(targetProfile.c_str());


  for(auto& arg : options->args)
  {
    arguments.push_back(arg.c_str());
  }

  for(auto& includeArgs : m_includeArgs)
  {
    arguments.push_back(includeArgs.c_str());
  }

  uint32_t                 codePage = DXC_CP_ACP;
  ComPtr<IDxcBlobEncoding> sourceBlob;
  HRESULT                  hres = m_impl->utils->LoadFile(fileFound.c_str(), &codePage, &sourceBlob);
  if(FAILED(hres))
  {
    compileResult.error = "file not loaded";
    return compileResult;
  }

  DxcBuffer buffer{};
  buffer.Encoding = DXC_CP_ACP;
  buffer.Ptr      = sourceBlob->GetBufferPointer();
  buffer.Size     = sourceBlob->GetBufferSize();

  ComPtr<IDxcResult> result{nullptr};
  hres = m_impl->compiler->Compile(&buffer, (LPCWSTR*)arguments.data(), uint32_t(arguments.size()),
                                   m_impl->includeHandler.Get(), IID_PPV_ARGS(&result));

  if(FAILED(hres))
  {
    compileResult.error = "compilation failed";
    return compileResult;
  }

  if(SUCCEEDED(hres))
  {
    result->GetStatus(&hres);
  }

  if(FAILED(hres) && (result))
  {
    ComPtr<IDxcBlobEncoding> errorBlob;
    hres = result->GetErrorBuffer(&errorBlob);
    if(SUCCEEDED(hres) && errorBlob)
    {
      compileResult.error = std::string((const char*)errorBlob->GetBufferPointer(), errorBlob->GetBufferSize());
    }
    else
    {
      compileResult.error = "compilation failed";
    }
    return compileResult;
  }

  ComPtr<IDxcBlob> code;
  hres = result->GetResult(&code);

  if(FAILED(hres))
  {
    compileResult.error = "result failed";
    return compileResult;
  }

  compileResult.spirv.resize(code->GetBufferSize());
  memcpy(compileResult.spirv.data(), code->GetBufferPointer(), code->GetBufferSize());

  if(m_callback)
  {
    m_callback(fileFound, compileResult.spirv.data(), compileResult.spirv.size() * sizeof(uint32_t));
  }

  return compileResult;
}

}  // namespace nvvkdxc
