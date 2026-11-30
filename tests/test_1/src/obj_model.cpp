#include "obj_model.h"
#include "model_fit.h"
#include <luxel/obj.h>
#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>

std::optional<std::string> read_text_file(const std::string& path)
{
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return std::nullopt;
	}
	// Del iterador de entrada hasta el final: todo el fichero, en una cadena.
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

ObjModel load_obj_model(luxel::Device& device, const std::string& file_name, float size)
{
	ObjModel model;
	model.file_name = file_name;

	// LUXEL_TEST_ASSETS_DIR la define tests/test_1/CMakeLists.txt (ruta absoluta a tests/assets).
	const std::string path = std::string(LUXEL_TEST_ASSETS_DIR) + "/" + file_name;
	const std::optional<std::string> text = read_text_file(path);
	if (!text) {
		model.error = std::format("no se encontró {}", path);
		std::cout << "OBJ: " << model.error << "\n";
		return model;
	}

	try {
		const auto start = std::chrono::steady_clock::now();
		const luxel::MeshData data = luxel::parse_obj(*text);
		const auto parsed = std::chrono::steady_clock::now();

		model.mesh.emplace(device, data);   // Mesh valida y lanza invalid_argument (p. ej. sin caras)
		model.fit = fit_model(data, size);
		model.vertex_count = model.mesh->vertex_count();
		model.index_count = model.mesh->index_count();
		std::cout << std::format("OBJ: {} = {} vértices, {} índices ({:.1f} ms en parse_obj)\n", file_name,
		                         model.vertex_count, model.index_count,
		                         std::chrono::duration<double, std::milli>(parsed - start).count());
	}
	catch (const std::exception& e) {
		model.mesh.reset();
		model.error = e.what();   // "obj línea 12: ..." si es de parse_obj
		std::cout << std::format("OBJ: {}: {}\n", file_name, model.error);
	}
	return model;
}
