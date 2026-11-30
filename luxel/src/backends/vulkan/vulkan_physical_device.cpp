#include "vulkan_physical_device.h"
#include "vulkan_platform.h"
#include <array>
#include <format>
#include <string>
#include <cstdint>
#include <utility>
#include <iostream>
#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace luxel::vulkan
{
	namespace
	{
		// Tabla de Features de Vulkan 1.0 (las de siempre: van en
		// PhysicalDeviceFeatures2::features).
		constexpr std::array k_features10 = {
			// Filtrado anisotrópico de texturas (hito 9c): todas las GPU de escritorio
			&vk::PhysicalDeviceFeatures::samplerAnisotropy
		};

		// Tabla de Features de Vulkan 1.2
		constexpr std::array k_features12 = {
			&vk::PhysicalDeviceVulkan12Features::descriptorIndexing,
			&vk::PhysicalDeviceVulkan12Features::runtimeDescriptorArray,
			&vk::PhysicalDeviceVulkan12Features::shaderSampledImageArrayNonUniformIndexing,
			&vk::PhysicalDeviceVulkan12Features::shaderStorageBufferArrayNonUniformIndexing,
			&vk::PhysicalDeviceVulkan12Features::descriptorBindingPartiallyBound,
			&vk::PhysicalDeviceVulkan12Features::descriptorBindingStorageBufferUpdateAfterBind,
			&vk::PhysicalDeviceVulkan12Features::descriptorBindingSampledImageUpdateAfterBind,
			&vk::PhysicalDeviceVulkan12Features::descriptorBindingStorageImageUpdateAfterBind,
			// Permite actualizar o escribir en un hueco de la tabla de descriptores mientras la GPU está en uso ejecutando comandos
			&vk::PhysicalDeviceVulkan12Features::descriptorBindingUpdateUnusedWhilePending,
			// No la queremos, evitamos complejidades definiendo el array de texturas grande y ya está, al menos por ahora
			//&vk::PhysicalDeviceVulkan12Features::descriptorBindingVariableDescriptorCount
		};

		// Tabla de Features de Vulkan 1.3
		constexpr std::array k_features13 = {
			&vk::PhysicalDeviceVulkan13Features::dynamicRendering,
			&vk::PhysicalDeviceVulkan13Features::synchronization2,
			// G2: dxc con -fspv-target-env=vulkan1.3 traduce el "discard" de HLSL a
			// OpDemoteToHelperInvocation (el píxel deja de escribir, pero sigue
			// ayudando a calcular las derivadas de sus vecinos, ddx/ddy y el mip
			// de Sample). Sin activarla, la validación rechaza los shaders con
			// discard. Obligatoria en toda GPU con Vulkan 1.3.
			&vk::PhysicalDeviceVulkan13Features::shaderDemoteToHelperInvocation
		};

		// Habilita todos los campos de la tabla poniéndolos a vk::True
		template <typename Struct, size_t N>
		void enable_all(Struct& s, const std::array<vk::Bool32 Struct::*, N>& table)
		{
			for (auto member : table) {
				s.*member = vk::True;
			}
		}

		// Comprueba que todos los campos de la tabla estén a vk::True en el dispositivo
		template <typename Struct, size_t N>
		bool all_supported(const Struct& s, const std::array<vk::Bool32 Struct::*, N>& table)
		{
			return std::ranges::all_of(table, [&](auto member) {
				return s.*member == vk::True;
			});
		}

		std::string get_formatted_driver_version(uint32_t vendor_id, uint32_t driver_version)
		{
			if (vendor_id == 0x10DE) { // NVIDIA
				uint32_t major = (driver_version >> 22) & 0x3FF;
				uint32_t minor = (driver_version >> 14) & 0xFF;
				uint32_t patch = (driver_version >> 6) & 0xFF;
				uint32_t build = driver_version & 0x3F;
				return std::format("{}.{}.{}.{}", major, minor, patch, build);
			}
			else if (vendor_id == 0x1002) { // AMD
				uint32_t major = (driver_version >> 22) & 0x3FF;
				uint32_t minor = (driver_version >> 14) & 0xFF;
				uint32_t patch = driver_version & 0x3FFF;
				return std::format("{}.{}.{}", major, minor, patch);
			}
			// Genérico / Estándar
			return std::format("{}.{}.{}",
				VK_VERSION_MAJOR(driver_version),
				VK_VERSION_MINOR(driver_version),
				VK_VERSION_PATCH(driver_version)
			);
		}

		bool check_device_extension_support(const vk::raii::PhysicalDevice& physical_device)
		{
			auto available_extensions = physical_device.enumerateDeviceExtensionProperties();

			return std::ranges::all_of(k_required_device_extensions, [&available_extensions](std::string_view required_ext)
			{
				return std::ranges::any_of(available_extensions, [required_ext](const vk::ExtensionProperties& ext)
				{
					return std::string_view(ext.extensionName) == required_ext;
				});
			});
		}

		bool supports_required_features(const vk::raii::PhysicalDevice& physical_device)
		{
			auto feature_chain = physical_device.getFeatures2<
				vk::PhysicalDeviceFeatures2,
				vk::PhysicalDeviceVulkan12Features,
				vk::PhysicalDeviceVulkan13Features
			>();

			return all_supported(feature_chain.get<vk::PhysicalDeviceFeatures2>().features, k_features10) &&
			       all_supported(feature_chain.get<vk::PhysicalDeviceVulkan12Features>(), k_features12) &&
				   all_supported(feature_chain.get<vk::PhysicalDeviceVulkan13Features>(), k_features13);
		}

		PhysicalDeviceRate rate_physical_device(const vk::raii::PhysicalDevice& physical_device, const RequestedDeviceMaximums& requsted_maximus)
		{
			PhysicalDeviceRate device_rate{
				.device = physical_device,
				.score = 0,
				.indices = {}
			};

			auto props_chain = physical_device.getProperties2<
				vk::PhysicalDeviceProperties2,
				vk::PhysicalDeviceVulkan12Properties,
				vk::PhysicalDeviceVulkan13Properties
			>();

			auto& device_props = props_chain.get<vk::PhysicalDeviceProperties2>();

			if (device_props.properties.apiVersion < vk::ApiVersion13) {
				return device_rate;
			}

			if (bool extensions_supported = check_device_extension_support(physical_device); !extensions_supported) {
				return device_rate;
			}

			if (bool features_supported = supports_required_features(physical_device); !features_supported) {
				return device_rate;
			}

			auto& vk12_props = props_chain.get<vk::PhysicalDeviceVulkan12Properties>();

			if (vk12_props.maxDescriptorSetUpdateAfterBindSampledImages < requsted_maximus.max_textures ||
				vk12_props.maxPerStageDescriptorUpdateAfterBindSampledImages < requsted_maximus.max_textures) {
				return device_rate;
			}
			if (vk12_props.maxDescriptorSetUpdateAfterBindStorageBuffers < requsted_maximus.max_storage_buffers ||
				vk12_props.maxPerStageDescriptorUpdateAfterBindStorageBuffers < requsted_maximus.max_storage_buffers) {
				return device_rate;
			}
			if (vk12_props.maxDescriptorSetUpdateAfterBindSamplers < requsted_maximus.max_samplers ||
				vk12_props.maxPerStageDescriptorUpdateAfterBindSamplers < requsted_maximus.max_samplers) {
				return device_rate;
			}

			uint32_t total_resources = requsted_maximus.max_textures + requsted_maximus.max_storage_buffers + requsted_maximus.max_samplers;
			if (device_props.properties.limits.maxPerStageResources < total_resources) {
				return device_rate;
			}

			device_rate.indices = find_queue_families(physical_device);
			if (!device_rate.indices.is_complete()) {
				return device_rate;
			}

			if (device_props.properties.deviceType == vk::PhysicalDeviceType::eDiscreteGpu) {
				device_rate.score += 1000;
			}
			else if (device_props.properties.deviceType == vk::PhysicalDeviceType::eIntegratedGpu) {
				device_rate.score += 500;
			}

			return device_rate;
		}

	} // namespace


	RequiredFeatures make_required_features()
	{
		RequiredFeatures device_features_chain{};

		enable_all(device_features_chain.get<vk::PhysicalDeviceFeatures2>().features, k_features10);
		enable_all(device_features_chain.get<vk::PhysicalDeviceVulkan12Features>(), k_features12);
		enable_all(device_features_chain.get<vk::PhysicalDeviceVulkan13Features>(), k_features13);

		return device_features_chain;
	}

	QueueFamilyIndices find_queue_families(const vk::raii::PhysicalDevice& physical_device)
	{
		QueueFamilyIndices indices{};
		auto queue_families = physical_device.getQueueFamilyProperties();

		for (uint32_t i = 0; i < queue_families.size(); ++i)
		{
			if (queue_families[i].queueFlags & vk::QueueFlagBits::eGraphics) {
				indices.graphics_family = i;
			}

			if (platform::queue_family_can_present(physical_device, i)) {
				indices.present_family = i;
			}

			// Si encontramos una familia de colas que soporte gráficos y present juntos, ya tenemos la mejor
			if (indices.graphics_family.has_value() &&
				indices.present_family.has_value()  &&
				indices.present_family.value() == indices.graphics_family.value())
			{
				break;
			}
		}

		return indices;
	}

	PhysicalDeviceRate select_physical_device(const vk::raii::Instance& vk_instance, const RequestedDeviceMaximums& dev_maximums)
	{
		auto physical_devices = vk_instance.enumeratePhysicalDevices();

		if (physical_devices.empty()) {
			throw std::runtime_error("Failed to find GPUs with Vulkan support."); // NOSONAR
		}

		PhysicalDeviceRate best_device{ .device = nullptr, .score = 0, .indices = {} };

		for (const auto& device : physical_devices)
		{
			auto cur_device = rate_physical_device(device, dev_maximums);

			if (cur_device.score > best_device.score) {
				best_device = std::move(cur_device);
			}
		}

		if (best_device.score == 0) {
			throw std::runtime_error("Failed to find a suitable GPU with Luxel requirements."); // NOSONAR
		}

		return best_device;
	}

	void print_physical_device_info(const vk::PhysicalDevice& physical_device)
	{
		auto properties = physical_device.getProperties2();

		auto tipo_dispositivo = [](vk::PhysicalDeviceType type)
			{
				using enum vk::PhysicalDeviceType;
				switch (type)
				{
				case eIntegratedGpu: return "GPU integrada";
				case eDiscreteGpu: return "GPU dedicada";
				case eVirtualGpu: return "GPU virtual";
				case eCpu: return "CPU";
				default: return "Dispositivo desconocido";
				}
			};

		std::cout << std::format("Dispositivo: {}\n", properties.properties.deviceName.data());
		std::cout << std::format("Tipo:        {}\n", tipo_dispositivo(properties.properties.deviceType));
		std::cout << std::format("Vendor ID:   0x{:04X}\n", properties.properties.vendorID);
		std::cout << std::format("Device ID:   0x{:04X}\n", properties.properties.deviceID);
		std::cout << std::format("Vulkan:      {}.{}.{}\n", vk::versionMajor(properties.properties.apiVersion),
			vk::versionMinor(properties.properties.apiVersion),
			vk::versionPatch(properties.properties.apiVersion));
		std::cout << std::format("Driver:      {}\n", get_formatted_driver_version(properties.properties.vendorID, properties.properties.driverVersion));
	}

} // namespace luxel::vulkan
