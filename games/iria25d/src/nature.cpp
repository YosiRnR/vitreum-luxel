#include "nature.h"
#include "image_loading.h"
#include "obj_model.h"   // read_text_file
#include <luxel/obj.h>
#include <exception>
#include <format>
#include <iostream>
#include <string_view>

namespace
{
	// Cómo se dibuja cada material del pack (por su nombre).
	struct MaterialStyle
	{
		bool has_texture;              // buscar Textures/<nombre>.png
		bool two_sided;                // tarjetas planas: se ven por los dos lados
		float alpha_cutoff;            // 0 = opaco; las tarjetas con alfa recortan
		luxel::math::Vector4f color;   // sRGB; con textura, blanco (manda ella)
	};

	MaterialStyle material_style(std::string_view name)
	{
		constexpr luxel::math::Vector4f white{ 1.0f, 1.0f, 1.0f, 1.0f };

		// Hojas (MapleTree_Leaves, Bush_Leaves...) y flores: tarjetas con el
		// dibujo de muchas hojas/pétalos y alfa alrededor. Sin recorte se vería
		// el rectángulo de cada tarjeta; sin dos caras, media copa desaparecería
		// al verla desde el otro lado. 0,5 = el borde a mitad del degradado.
		if (name.ends_with("_Leaves") || name == "Flowers") {
			return { true, true, 0.5f, white };
		}
		// Grass.png es un degradado de verdes que se aplica a lo largo de cada
		// brizna (sin alfa): solo hacen falta las dos caras.
		if (name == "Grass") {
			return { true, true, 0.0f, white };
		}
		// Grass_Large usa "None" (sin textura ni UV en el OBJ): un verde liso.
		if (name == "None") {
			return { false, true, 0.0f, { 0.42f, 0.62f, 0.28f, 1.0f } };
		}
		// Corteza, troncos, rocas: sólidos cerrados, culling normal.
		return { true, false, 0.0f, white };
	}
}

NatureLibrary::NatureLibrary(luxel::Device& device, luxel::Renderer3D& renderer, std::string directory)
	: m_device(device)
	, m_renderer(renderer)
	, m_directory(std::move(directory))
{
	// Lineal con Repeat (la corteza repite su textura a lo largo del tronco) y
	// anisotropía: los troncos se ven de lado.
	m_sampler = device.create_sampler({
		.mag_filter     = luxel::SamplerFilter::Linear,
		.min_filter     = luxel::SamplerFilter::Linear,
		.mip_filter     = luxel::SamplerFilter::Linear,
		.max_anisotropy = 8.0f
	});
}

luxel::MaterialHandle NatureLibrary::material_for(const std::string& material_name)
{
	// Un material por NOMBRE, compartido por todos los modelos que lo usan (las
	// cinco variantes de arce usan MapleTree_Bark): una sola textura subida y,
	// al dibujar, los mismos datos de material.
	if (const auto it = m_materials.find(material_name); it != m_materials.end()) {
		return it->second;
	}

	const MaterialStyle style = material_style(material_name);
	luxel::Ref<luxel::Texture> texture;
	if (style.has_texture) {
		// Con mipmaps: casi todo se ve pequeño y lejos (sin ellos, las hojas
		// harían "chispas" al moverse la cámara).
		texture = load_png_texture(m_device, m_directory + "Textures/" + material_name + ".png", luxel::k_full_mip_chain);
	}
	// Sin textura (falta el PNG o no tiene): el color del estilo, o un gris si
	// el estilo esperaba textura (se ve que falta algo, pero no rompe nada).
	const luxel::math::Vector4f color = (style.has_texture && !texture) ? luxel::math::Vector4f{ 0.6f, 0.6f, 0.6f, 1.0f }
	                                                                    : style.color;

	const luxel::MaterialHandle handle = m_renderer.create_material({
		.base_color   = color,
		.base_texture = texture.get(),
		.sampler      = m_sampler.get(),
		.alpha_cutoff = texture ? style.alpha_cutoff : 0.0f,   // sin textura no hay alfa que recortar
		.two_sided    = style.two_sided
	});
	if (texture) {
		m_textures.push_back(std::move(texture));   // el material ya guarda un Ref; esto es solo para contarlas
	}
	m_materials.emplace(material_name, handle);
	return handle;
}

const PartedModel* NatureLibrary::load(const std::string& name)
{
	if (const auto it = m_models.find(name); it != m_models.end()) {
		return it->second.get();   // nullptr si ya falló antes
	}
	auto& slot = m_models[name];   // apuntado ya (nullptr): un fallo no se reintenta

	const std::string path = std::string(LUXEL_TEST_ASSETS_DIR) + "/" + m_directory + "OBJ/" + name + ".obj";
	const std::optional<std::string> text = read_text_file(path);
	if (!text) {
		std::cout << std::format("Vegetación: no se encontró {}\n", path);
		return nullptr;
	}

	try {
		auto model = std::make_unique<PartedModel>();
		model->name = name;
		for (luxel::ObjPart& part : luxel::parse_obj_parts(*text)) {
			const luxel::MaterialHandle material = material_for(part.material);
			luxel::Mesh mesh(m_device, part.mesh);
			model->vertex_count += mesh.vertex_count();
			model->parts.push_back({ std::move(part.material), std::move(mesh), material });
		}
		slot = std::move(model);
	}
	catch (const std::exception& e) {
		// parse_obj_parts (con la línea), Mesh (malla vacía) o create_material.
		std::cout << std::format("Vegetación: {}: {}\n", name, e.what());
	}
	return slot.get();
}

void NatureLibrary::submit(luxel::Renderer3D& renderer, const PartedModel& model, const luxel::math::Matrix4x4& transform)
{
	for (const ModelPart& part : model.parts) {
		renderer.submit(part.mesh, transform, part.material);
	}
}
