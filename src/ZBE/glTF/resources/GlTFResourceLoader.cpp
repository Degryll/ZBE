/**
* Copyright 2015 Batis Degryll Ludo
* @file GlTFResourceLoader.cpp
* @since 2021-05-17
* @date 2021-05-17
* @author Batis Degryll Ludo
*/

#include <forward_list>
#include <map>
#include <spdlog/spdlog.h>
#include <utility>

#include "ZBE/glTF/resources/GlTFResourceLoader.h"

namespace zbe {
  void GlTFResourceLoader::load(std::filesystem::path filePath) {
    using namespace std::string_literals;
    tinygltf::TinyGLTF loader;
    tinygltf::Model model;
    std::string err;
    std::string warn;

    std::string filePathStr = filePath.string();
    std::replace(filePathStr.begin(), filePathStr.end(), '\\', '/');
    bool res = loader.LoadASCIIFromFile(&model, &err, &warn, filePathStr);
    //bool res = loader.LoadASCIIFromFile(&model, &err, &warn, filePath.string());

    if (!warn.empty()) {
      SysError::setError(std::string("WARNING: GlTFResourceLoader:") + warn);
    }

    if (!err.empty()) {
      SysError::setError(std::string("ERROR: GlTFResourceLoader:") + err);
    }

    if (!res) {
      SysError::setError("ERROR: Failed to load glTF "s + filePath.string());
      return;
    }

    auto modelName = model.meshes[0u].name;
    const tinygltf::Mesh &mesh = model.meshes[0u];
    const tinygltf::Primitive &primitive = mesh.primitives[0u];

    static const std::string variantsExtension = "KHR_materials_variants";
    std::vector<std::pair<std::string, int>> variants;
    auto modelVariantsIt = model.extensions.find(variantsExtension);
    const bool hasVariants = modelVariantsIt != model.extensions.end();

    if (hasVariants) {
      if (!modelVariantsIt->second.IsObject()) {
        SysError::setError("ERROR: Invalid KHR_materials_variants extension in glTF "s + filePath.string());
        return;
      }
      const tinygltf::Value &variantsValue = modelVariantsIt->second.Get("variants");
      if (!variantsValue.IsArray() || variantsValue.ArrayLen() == 0) {
        SysError::setError("ERROR: Invalid KHR_materials_variants extension in glTF "s + filePath.string());
        return;
      }

      auto primitiveVariantsIt = primitive.extensions.find(variantsExtension);
      for (size_t variantIdx = 0; variantIdx < variantsValue.ArrayLen(); ++variantIdx) {
        const tinygltf::Value &variantValue = variantsValue.Get(variantIdx);
        if (!variantValue.IsObject()) {
          SysError::setError("ERROR: Invalid glTF variant in "s + filePath.string());
          return;
        }
        const tinygltf::Value &variantNameValue = variantValue.Get("name");
        std::string variantName = variantNameValue.IsString() && !variantNameValue.Get<std::string>().empty()
          ? variantNameValue.Get<std::string>()
          : "variant_"s + std::to_string(variantIdx);
        int materialIdx = primitive.material;

        if (primitiveVariantsIt != primitive.extensions.end()) {
          if (!primitiveVariantsIt->second.IsObject()) {
            SysError::setError("ERROR: Invalid KHR_materials_variants mappings in glTF "s + filePath.string());
            return;
          }
          const tinygltf::Value &mappingsValue = primitiveVariantsIt->second.Get("mappings");
          if (!mappingsValue.IsArray()) {
            SysError::setError("ERROR: Invalid KHR_materials_variants mappings in glTF "s + filePath.string());
            return;
          }

          for (size_t mappingIdx = 0; mappingIdx < mappingsValue.ArrayLen(); ++mappingIdx) {
            const tinygltf::Value &mappingValue = mappingsValue.Get(mappingIdx);
            if (!mappingValue.IsObject()) {
              SysError::setError("ERROR: Invalid KHR_materials_variants mapping in glTF "s + filePath.string());
              return;
            }
            const tinygltf::Value &mappingVariants = mappingValue.Get("variants");
            if (!mappingVariants.IsArray()) {
              SysError::setError("ERROR: Invalid KHR_materials_variants mapping variants in glTF "s + filePath.string());
              return;
            }

            bool materialMapped = false;
            for (size_t mappedVariantIdx = 0; mappedVariantIdx < mappingVariants.ArrayLen(); ++mappedVariantIdx) {
              const tinygltf::Value &mappedVariant = mappingVariants.Get(mappedVariantIdx);
              if (!mappedVariant.IsInt()) {
                SysError::setError("ERROR: Invalid variant index in glTF "s + filePath.string());
                return;
              }
              const int mappedVariantIndex = mappedVariant.GetNumberAsInt();
              if (mappedVariantIndex < 0 || mappedVariantIndex >= static_cast<int>(variantsValue.ArrayLen())) {
                SysError::setError("ERROR: Variant index out of range in glTF "s + filePath.string());
                return;
              }
              if (mappedVariantIndex == static_cast<int>(variantIdx)) {
                const tinygltf::Value &mappedMaterial = mappingValue.Get("material");
                if (!mappedMaterial.IsInt()) {
                  SysError::setError("ERROR: Invalid material mapping for glTF variant "s + variantName);
                  return;
                }
                const int mappedMaterialIdx = mappedMaterial.GetNumberAsInt();
                if (mappedMaterialIdx < 0 || mappedMaterialIdx >= static_cast<int>(model.materials.size())) {
                  SysError::setError("ERROR: Material index out of range for glTF variant "s + variantName);
                  return;
                }
                materialIdx = mappedMaterialIdx;
                materialMapped = true;
                break;
              }
            }
            if (materialMapped) {
              break;
            }
          }
        }

        variants.emplace_back(std::move(variantName), materialIdx);
      }
    } else {
      variants.emplace_back(std::string{}, primitive.material);
    }

    GLuint vao = bindModel(model);
    GLsizei nvertex = static_cast<GLsizei>(model.accessors[static_cast<unsigned>(primitive.indices)].count);
    uint64_t modelId = modelStore->storeModel(vao, nvertex);

    GLenum  mode = static_cast<GLenum>(primitive.mode);
    GLenum  type = static_cast<GLenum>(model.accessors[static_cast<unsigned>(primitive.indices)].componentType);
    char* off = 0;
    off += model.accessors[static_cast<unsigned>(primitive.indices)].byteOffset;
    const GLvoid* offset = off;
    dict->insert("model."s + modelName, modelId);

    std::map<int, GLuint> textureIds;
    for (size_t variantIdx = 0; variantIdx < variants.size(); ++variantIdx) {
      const auto &[variantName, materialIdx] = variants[variantIdx];
      int textureIdx = model.textures.empty() ? -1 : 0;
      if (materialIdx >= 0) {
        if (materialIdx >= static_cast<int>(model.materials.size())) {
          SysError::setError("ERROR: Invalid material index for glTF variant "s + variantName);
          continue;
        }
        const int materialTextureIdx = model.materials[static_cast<unsigned>(materialIdx)]
          .pbrMetallicRoughness.baseColorTexture.index;
        if (materialTextureIdx >= 0) {
          textureIdx = materialTextureIdx;
        }
      }

      auto textureIt = textureIds.find(textureIdx);
      if (textureIt == textureIds.end()) {
        textureIt = textureIds.emplace(textureIdx, bindTextures(model, textureIdx)).first;
      }
      const GLuint texId = textureIt->second;
      auto graphics = std::make_shared<OGLGraphics>(OGLGraphics{vao, texId, mode, nvertex, type, offset});

      if (hasVariants) {
        graphicsStore->insert("graphics."s + modelName + "."s + variantName, graphics);
        if (variantIdx == 0u) {
          graphicsStore->insert("graphics."s + modelName, graphics);
        }
      } else {
        graphicsStore->insert("graphics."s + modelName, graphics);
      }
    }
  }

  GLuint GlTFResourceLoader::bindModel(tinygltf::Model &model) {
    std::vector<GLuint> vbos;
    GLuint vao;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    const tinygltf::Scene &scene = model.scenes[static_cast<unsigned>(model.defaultScene)];
    for (size_t i = 0; i < scene.nodes.size(); ++i) {
      assert((scene.nodes[i] >= 0) && (scene.nodes[i] < static_cast<int>(model.nodes.size())));
      //bindModelNodes(vbos, model, model.nodes[scene.nodes[i]]);
      bindModelNodes(vbos, model, scene.nodes[i]);
    }

    glBindVertexArray(0);
    for (auto vbo : vbos) {
      glDeleteBuffers(1, &vbo);
    }
    return vao;
  }

  void GlTFResourceLoader::bindModelNodes(std::vector<GLuint>& vbos, tinygltf::Model &model, /*tinygltf::Node &node*/ int nodeIdx) {
    tinygltf::Node &node = model.nodes[static_cast<unsigned>(nodeIdx)];
    if ((node.mesh >= 0) && (node.mesh < static_cast<int>(model.meshes.size()))) {
      //bindMesh(vbos, model, model.meshes[node.mesh]);
      bindMesh(vbos, model, node.mesh);
    }

    for (size_t i = 0; i < node.children.size(); i++) {
      assert((node.children[i] >= 0) && (node.children[i] < static_cast<int>(model.nodes.size())));
      //bindModelNodes(vbos, model, model.nodes[node.children[i]]);
      bindModelNodes(vbos, model, node.children[i]);
    }
  }

  void GlTFResourceLoader::bindMesh(std::vector<GLuint>& vbos, tinygltf::Model &model, /*tinygltf::Mesh &mesh*/ int meshIdx) {
    using namespace std::string_literals;
    tinygltf::Mesh &mesh = model.meshes[static_cast<unsigned>(meshIdx)];
    for (size_t i = 0; i < model.bufferViews.size(); ++i) {
      const tinygltf::BufferView &bufferView = model.bufferViews[i];
      if (bufferView.target == 0) {  // TODO impl drawarrays
        SPDLOG_WARN("bufferView.target is zero for model "s + mesh.name);
        vbos.push_back(0);
        continue;  // Unsupported bufferView.
                   /*
                     From spec2.0 readme:
                     https://github.com/KhronosGroup/glTF/tree/master/specification/2.0
                              ... drawArrays function should be used with a count equal to
                     the count            property of any of the accessors referenced by the
                     attributes            property            (they are all equal for a given
                     primitive).
                   */
      }  // if bufferView.target == 0

      const tinygltf::Buffer &buffer = model.buffers[static_cast<unsigned>(bufferView.buffer)];

      GLuint vbo;
      glGenBuffers(1, &vbo);
      vbos.push_back(vbo);
      glBindBuffer(static_cast<GLenum>(bufferView.target), vbo);

      glBufferData(static_cast<GLenum>(bufferView.target), static_cast<GLsizeiptr>(bufferView.byteLength), &buffer.data.at(0) + bufferView.byteOffset, GL_STATIC_DRAW);
      if(i==0) { // TODO sacar este codigo de aqui usando ek indices que se lee mas abajo para "POSITION" en lugar de asumir que es el cero.
        // o, simplemente, leer antes ese indice y usarlo en este if...
        std::shared_ptr<std::forward_list<Triangle3D>> listT3D = std::make_shared<std::forward_list<Triangle3D>>();
        
        // TODO revisar los tipos que realmente debemos usar aqui
        const void* pcc = &buffer.data.at(0) + bufferView.byteOffset;
        void* pc =  const_cast<void*>(pcc);
        float* p = static_cast<float*>(pc);

        uint64_t ne = bufferView.byteLength / (sizeof(float) * 3u * 3u);
        auto modelName = model.meshes[0].name;
        for(uint64_t j = 0; j < ne; ++j) {
          uint64_t index = j * 9u; 
          Point3D a{static_cast<double>(p[index+0]),static_cast<double>(p[index+1]),static_cast<double>(p[index+2])};
          Point3D b{static_cast<double>(p[index+3]),static_cast<double>(p[index+4]),static_cast<double>(p[index+5])};
          Point3D c{static_cast<double>(p[index+6]),static_cast<double>(p[index+7]),static_cast<double>(p[index+8])};
          Triangle3D t{a,b,c};
          listT3D->push_front(t);
        }
        triangle3DListRsrc->insert("TriangleList."s + modelName, listT3D);
      }
    }  // for model.bufferViews

    for (size_t i = 0; i < mesh.primitives.size(); ++i) {
      tinygltf::Primitive primitive = mesh.primitives[i];
      tinygltf::Accessor indexAccessor = model.accessors[static_cast<unsigned>(primitive.indices)];


      for (auto &attrib : primitive.attributes) {
        tinygltf::Accessor accessor = model.accessors[static_cast<unsigned>(attrib.second)];
        int byteStride = accessor.ByteStride(model.bufferViews[static_cast<unsigned>(accessor.bufferView)]);
        glBindBuffer(GL_ARRAY_BUFFER, vbos[static_cast<unsigned>(accessor.bufferView)]);

        int size = 1;
        if (accessor.type != TINYGLTF_TYPE_SCALAR) {
          size = accessor.type;
        }

        GLuint vaa = 0;
        bool valid = false;
        if (attrib.first.compare("POSITION") == 0) { vaa = 0; valid = true;}
        if (attrib.first.compare("NORMAL") == 0) { vaa = 2; valid = true;}
        if (attrib.first.compare("TEXCOORD_0") == 0) { vaa = 1; valid = true;}
        if (valid) {
          char* pv = 0;
          pv += accessor.byteOffset;
          glEnableVertexAttribArray(vaa);
          glVertexAttribPointer(vaa, size, static_cast<unsigned>(accessor.componentType),
                                accessor.normalized ? GL_TRUE : GL_FALSE,
                                byteStride, static_cast<const GLvoid *>(pv));
        } else {
          SPDLOG_WARN("vaa missing for attribute " + attrib.first + " in model " + mesh.name);
        }
      }  // for attributes
    }  // for primitives

  // return vbos;
  }  // bindMesh

  GLuint GlTFResourceLoader::bindTextures(tinygltf::Model &model, int textureIdx) {
    using namespace std::string_literals;
    if (textureIdx >= 0 && textureIdx < static_cast<int>(model.textures.size())) {
      tinygltf::Texture &tex = model.textures[static_cast<unsigned>(textureIdx)];

      if (tex.source > -1) {
        if (tex.source >= static_cast<int>(model.images.size())) {
          SysError::setError("ERROR: Invalid image index in glTF texture.");
          return 0;
        }

        GLuint texid;
        glGenTextures(1, &texid);

        tinygltf::Image &image = model.images[static_cast<unsigned>(tex.source)];

        glBindTexture(GL_TEXTURE_2D, texid);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

        GLenum format = GL_RGBA;

        if (image.component == 1) {
          format = GL_RED;
        } else if (image.component == 2) {
          format = GL_RG;
        } else if (image.component == 3) {
          format = GL_RGB;
        } else {
          // ???
        }

        GLenum type = GL_UNSIGNED_BYTE;
        if (image.bits == 8) {
          // ok
        } else if (image.bits == 16) {
          type = GL_UNSIGNED_SHORT;
        } else {
          // ???
        }

        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0,
                     format, type, &image.image.at(0));

        uint64_t textureId = texStore->storeTexture(texid);
        auto textureName = image.uri; //

        //std::replace(textureName.begin(), textureNames.end(), '.', '_');
        std::replace(textureName.begin(), textureName.end(), '\\', '.');
        std::replace(textureName.begin(), textureName.end(), '/', '.');
        // "textures.zbe.data.images.Cube_BaseColor.png"
        dict->insert("texture."s + textureName, textureId);
        return texid;
      }  // if tex.source
    } else if (textureIdx >= 0) {
      SysError::setError("ERROR: Invalid texture index in glTF material.");
    }  // if model.textures.size
    return 0;
  }  // bindTextures



}  // namespace zbe
