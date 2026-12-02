// Materiales, texturas, imágenes y samplers de glTF (GL3). Reglas en
// docs/gltf-design.md.

#include "gltf_document.h"
#include "gltf_json.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace luxel::detail
{
	namespace
	{
		// Constantes de OpenGL que usa glTF en los samplers.
		constexpr size_t k_nearest = 9728;
		constexpr size_t k_linear = 9729;
		constexpr size_t k_nearest_mipmap_nearest = 9984;
		constexpr size_t k_linear_mipmap_nearest = 9985;
		constexpr size_t k_nearest_mipmap_linear = 9986;
		constexpr size_t k_linear_mipmap_linear = 9987;
		constexpr size_t k_clamp_to_edge = 33071;
		constexpr size_t k_mirrored_repeat = 33648;
		constexpr size_t k_repeat = 10497;

		gltf::Wrap read_wrap(const json::Value& object, std::string_view key, std::string_view where)
		{
			const size_t value = optional_size(object, key, where).value_or(k_repeat);
			switch (value)
			{
			case k_repeat: return gltf::Wrap::Repeat;
			case k_clamp_to_edge: return gltf::Wrap::ClampToEdge;
			case k_mirrored_repeat: return gltf::Wrap::MirroredRepeat;
			default: gltf_error(where, quoted(key) + " = " + std::to_string(value) + " desconocido");
			}
		}

		// baseColorFactor: 4 números en [0, 1].
		std::array<float, 4> read_color(const json::Value& object, std::string_view where)
		{
			std::array<float, 4> color{ 1.0f, 1.0f, 1.0f, 1.0f };
			const json::Array* array = optional_array(object, "baseColorFactor", where);
			if (!array) { return color; }
			if (array->size() != 4) { gltf_error(where, "baseColorFactor tiene que tener 4 n\xC3\xBAmeros"); }
			for (size_t i = 0; i < 4; ++i)
			{
				const std::optional<double> value = (*array)[i].as_number();
				// !(x >= 0 && x <= 1) también rechaza el NaN (aunque JSON no lo tiene).
				if (!value || !(*value >= 0.0 && *value <= 1.0)) {
					gltf_error(where, "baseColorFactor tiene que ir de 0 a 1");
				}
				color[i] = static_cast<float>(*value);
			}
			return color;
		}

		// El "data:image/png;base64,..." -> "image/png".
		std::string data_uri_mime_type(std::string_view uri)
		{
			const std::string_view header = uri.substr(5, uri.find(',') - 5);   // tras "data:"
			return std::string(header.substr(0, header.find(';')));
		}
	}

	std::vector<gltf::Material> read_materials(const GltfDocument& doc, std::vector<std::string>& warnings)
	{
		std::vector<gltf::Material> materials;
		const json::Array* array = optional_array(doc.root, "materials", "materials");
		if (!array) { return materials; }
		const size_t texture_count = array_size(doc.root, "textures");

		for (size_t i = 0; i < array->size(); ++i)
		{
			const std::string where = item("materials", i);
			const json::Value& object = (*array)[i];
			require_object(object, where);

			gltf::Material material;
			material.name = std::string(optional_string(object, "name", where).value_or(""));

			if (const json::Value* pbr = optional_object(object, "pbrMetallicRoughness", where))
			{
				const std::string pbr_where = where + ".pbrMetallicRoughness";
				material.base_color = read_color(*pbr, pbr_where);
				if (const json::Value* info = optional_object(*pbr, "baseColorTexture", pbr_where))
				{
					const std::string info_where = pbr_where + ".baseColorTexture";
					const std::optional<uint32_t> index = optional_index(*info, "index", texture_count, info_where);
					if (!index) { gltf_error(info_where, "falta \"index\""); }
					const size_t tex_coord = optional_size(*info, "texCoord", info_where).value_or(0);
					if (tex_coord != 0) {
						warnings.push_back(info_where + ": usa TEXCOORD_" + std::to_string(tex_coord) +
							" (solo se lee TEXCOORD_0): se dibuja sin textura");
					}
					else {
						material.base_texture = index;
					}
					if (const json::Value* extensions = optional_object(*info, "extensions", info_where);
						extensions && extensions->find("KHR_texture_transform")) {
						warnings.push_back(info_where + ": KHR_texture_transform se ignora");
					}
				}
			}

			const std::string_view mode = optional_string(object, "alphaMode", where).value_or("OPAQUE");
			if (mode == "OPAQUE") { material.alpha_mode = gltf::AlphaMode::Opaque; }
			else if (mode == "MASK") { material.alpha_mode = gltf::AlphaMode::Mask; }
			else if (mode == "BLEND") {
				material.alpha_mode = gltf::AlphaMode::Blend;
				warnings.push_back(where + ": alphaMode BLEND se dibuja opaco (Renderer3D a\xC3\xBAn no tiene transparencia)");
			}
			else { gltf_error(where, "alphaMode " + quoted(mode) + " desconocido"); }

			material.alpha_cutoff = optional_float(object, "alphaCutoff", where).value_or(0.5f);
			if (!(material.alpha_cutoff >= 0.0f)) { gltf_error(where, "alphaCutoff negativo"); }
			material.double_sided = optional_bool(object, "doubleSided", where).value_or(false);
			materials.push_back(std::move(material));
		}
		return materials;
	}

	std::vector<gltf::Texture> read_textures(const GltfDocument& doc, std::vector<std::string>& warnings)
	{
		std::vector<gltf::Texture> textures;
		const json::Array* array = optional_array(doc.root, "textures", "textures");
		if (!array) { return textures; }
		const size_t image_count = array_size(doc.root, "images");
		const size_t sampler_count = array_size(doc.root, "samplers");

		for (size_t i = 0; i < array->size(); ++i)
		{
			const std::string where = item("textures", i);
			const json::Value& object = (*array)[i];
			require_object(object, where);

			gltf::Texture texture;
			texture.image = optional_index(object, "source", image_count, where);
			texture.sampler = optional_index(object, "sampler", sampler_count, where);
			// Sin "source", la imagen la daría una extensión (KTX2, WebP...).
			if (!texture.image) { warnings.push_back(where + ": sin \"source\" (imagen en una extensi\xC3\xB3n no admitida)"); }
			textures.push_back(texture);
		}
		return textures;
	}

	std::vector<gltf::Image> read_images(const GltfDocument& doc)
	{
		std::vector<gltf::Image> images;
		const json::Array* array = optional_array(doc.root, "images", "images");
		if (!array) { return images; }

		for (size_t i = 0; i < array->size(); ++i)
		{
			const std::string where = item("images", i);
			const json::Value& object = (*array)[i];
			require_object(object, where);

			gltf::Image image;
			image.name = std::string(optional_string(object, "name", where).value_or(""));
			image.mime_type = std::string(optional_string(object, "mimeType", where).value_or(""));
			const std::optional<std::string_view> uri = optional_string(object, "uri", where);
			const std::optional<uint32_t> view_index = optional_index(object, "bufferView", doc.buffer_views.size(), where);

			if (uri.has_value() == view_index.has_value()) {
				gltf_error(where, "tiene que tener \"uri\" o \"bufferView\" (uno de los dos)");
			}
			if (view_index)
			{
				if (image.mime_type.empty()) { gltf_error(where, "con \"bufferView\" hace falta \"mimeType\""); }
				const BufferView& view = doc.buffer_views[*view_index];
				const std::vector<std::byte>& buffer = doc.buffers[view.buffer];
				const auto first = buffer.begin() + static_cast<std::ptrdiff_t>(view.byte_offset);
				image.data.assign(first, first + static_cast<std::ptrdiff_t>(view.byte_length));
			}
			else if (std::optional<std::vector<std::byte>> data = decode_data_uri(*uri, where))
			{
				image.data = std::move(*data);
				if (image.mime_type.empty()) { image.mime_type = data_uri_mime_type(*uri); }
			}
			else
			{
				image.uri = decode_uri_percent(*uri);
				if (image.uri.empty()) { gltf_error(where, "\"uri\" vac\xC3\xAD" "a"); }
			}
			images.push_back(std::move(image));
		}
		return images;
	}

	std::vector<gltf::Sampler> read_samplers(const GltfDocument& doc)
	{
		std::vector<gltf::Sampler> samplers;
		const json::Array* array = optional_array(doc.root, "samplers", "samplers");
		if (!array) { return samplers; }

		for (size_t i = 0; i < array->size(); ++i)
		{
			const std::string where = item("samplers", i);
			const json::Value& object = (*array)[i];
			require_object(object, where);

			gltf::Sampler sampler;
			if (const std::optional<size_t> mag = optional_size(object, "magFilter", where))
			{
				if (*mag == k_nearest) { sampler.mag_filter = gltf::Filter::Nearest; }
				else if (*mag == k_linear) { sampler.mag_filter = gltf::Filter::Linear; }
				else { gltf_error(where, "magFilter " + std::to_string(*mag) + " desconocido"); }
			}
			if (const std::optional<size_t> min = optional_size(object, "minFilter", where))
			{
				// Cada valor de OpenGL junta dos cosas: el filtro dentro de un
				// nivel y cómo se pasa de un nivel de mipmap a otro.
				using F = gltf::Filter;
				using M = gltf::MipFilter;
				switch (*min)
				{
				case k_nearest:                sampler.min_filter = F::Nearest; sampler.mip_filter = M::None; break;
				case k_linear:                 sampler.min_filter = F::Linear;  sampler.mip_filter = M::None; break;
				case k_nearest_mipmap_nearest: sampler.min_filter = F::Nearest; sampler.mip_filter = M::Nearest; break;
				case k_linear_mipmap_nearest:  sampler.min_filter = F::Linear;  sampler.mip_filter = M::Nearest; break;
				case k_nearest_mipmap_linear:  sampler.min_filter = F::Nearest; sampler.mip_filter = M::Linear; break;
				case k_linear_mipmap_linear:   sampler.min_filter = F::Linear;  sampler.mip_filter = M::Linear; break;
				default: gltf_error(where, "minFilter " + std::to_string(*min) + " desconocido");
				}
			}
			sampler.wrap_s = read_wrap(object, "wrapS", where);
			sampler.wrap_t = read_wrap(object, "wrapT", where);
			samplers.push_back(sampler);
		}
		return samplers;
	}
}

namespace luxel::gltf
{
	std::array<float, 4> srgb_base_color(const Material& material)
	{
		std::array<float, 4> color = material.base_color;
		for (size_t i = 0; i < 3; ++i) {
			color[i] = std::pow(std::clamp(color[i], 0.0f, 1.0f), 1.0f / 2.2f);
		}
		return color;
	}
}
