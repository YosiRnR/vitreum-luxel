// Pruebas de la destruccion diferida (hito 4).
//
// Es un test de "caja blanca": incluye cabeceras privadas de luxel (ver el
// CMakeLists de esta carpeta) para poder encolar un recurso en el VulkanDevice.
// Cuando existan Buffer/Texture reales, esta clase TestResource desaparece:
// los recursos reales harian exactamente lo mismo en su on_zero_refs().

#include <vitreum/vitreum.h>
#include <luxel/luxel.h>
#include <luxel/renderer2d.h>
#include <luxel/mesh.h>
#include <luxel/renderer3d.h>
#include "backends/vulkan/vulkan_device.h"
#include "backends/vulkan/vulkan_frame_allocator.h"
#include "backends/vulkan/vulkan_memory_allocator.h"
#include "backends/vulkan/vulkan_memory_block.h"
#include "texture_validation.h"
#include "backends/vulkan/vulkan_mipmaps.h"
#include <stdexcept>
#include <iostream>
#include <utility>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>
#include <span>
#include <array>
#include <limits>
#include "shader_vs_spv.h"
#include "shader_ps_spv.h"

namespace
{
	int g_failures = 0;

	void check(bool condition, const char* what, int line)
	{
		if (!condition) {
			++g_failures;
			std::cout << "  FALLO (linea " << line << "): " << what << "\n";
		}
	}
}

#define CHECK(cond) check((cond), #cond, __LINE__)

// Recurso minimo con destruccion diferida. Pone *destroyed a true cuando se
// ejecuta su destructor (es decir, cuando la cola de borrado lo elimina).
class TestResource : public luxel::RefCounted
{
public:
	TestResource(luxel::Ref<luxel::Device> device, bool* destroyed)
		: m_device(std::move(device)), m_destroyed(destroyed) {}

	~TestResource() override { *m_destroyed = true; }

protected:
	void on_zero_refs() const override
	{
		auto* self = const_cast<TestResource*>(this);

		// Sacamos el Ref del miembro a un local ANTES de encolar: ese local debe
		// ser lo ultimo que se destruye, porque si era la ultima referencia al
		// device, su destructor vaciara la cola y hara delete de "this".
		luxel::Ref<luxel::Device> device = std::move(self->m_device);
		static_cast<luxel::vulkan::VulkanDevice*>(device.get())->enqueue_destroy(self);
	}

private:
	luxel::Ref<luxel::Device> m_device;
	bool* m_destroyed;
};

static luxel::Ref<luxel::Device> make_device()
{
	return luxel::create_device({ .backend = luxel::Backend::Vulkan, .debug = true });
}

// Entorno con ventana y swapchain para poder ejecutar frames.
// La ventana se recibe de fuera porque vitreum todavia no permite crear dos
// ventanas en el mismo proceso (la clase de ventana se registra en cada create).
struct FrameRig
{
	luxel::Ref<luxel::Device> device = make_device();
	luxel::Ref<luxel::Swapchain> swapchain;

	explicit FrameRig(vitreum::Window& window)
	{
		luxel::WindowHandle handle{};
		auto native = window.native_handle();
		handle.platform = luxel::PlatformType::Windows;
		handle.windows.hinstance = native.win32.hinstance;
		handle.windows.hwnd = native.win32.hwnd;

		swapchain = device->create_swapchain({
			.window = handle,
			.size = { 640, 480 },
			.vsync = true
		});
	}

	// Antes de destruir la swapchain hay que dejar la GPU quieta.
	~FrameRig() { device->wait_idle(); }

	// Un frame completo (begin + clear + end). Devuelve false si no se pudo pintar.
	bool run_frame()
	{
		auto* frame = device->begin_frame(*swapchain);
		if (frame == nullptr) {
			return false;
		}
		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		frame->commands().end_rendering();
		device->end_frame(*frame);
		return true;
	}

	// Solo begin_frame (para soltar el recurso "durante" el frame).
	luxel::Frame* begin() { return device->begin_frame(*swapchain); }
	void end(luxel::Frame& f) { device->end_frame(f); }
};

// 1. Soltar el ultimo Ref no destruye en el acto: va a la cola.
static void test_not_destroyed_immediately()
{
	std::cout << "[1] no se destruye al soltar el ultimo Ref\n";
	bool destroyed = false;
	auto device = make_device();
	{
		luxel::Ref<TestResource> res(new TestResource(device, &destroyed));
	}
	CHECK(!destroyed);
}

// 2. Si el Ref del recurso era lo ultimo que mantenia vivo al device, el
//    destructor del device debe vaciar la cola (sin fugas, sin doble release).
static void test_device_destroyed_by_last_resource()
{
	std::cout << "[2] el ultimo Ref es el del recurso: el device vacia la cola al morir\n";
	bool destroyed = false;
	auto device = make_device();
	luxel::Ref<TestResource> res(new TestResource(device, &destroyed));

	device = {};   // el usuario suelta el device; lo retiene el recurso
	CHECK(!destroyed);
	res = {};      // el recurso se encola, suelta el device, el device muere y vacia la cola
	CHECK(destroyed);
}

// 3. Soltado ENTRE frames: el frame anterior (N-1) puede seguir en la GPU.
//    No debe destruirse hasta que ese frame haya terminado (2 begin_frame despues).
static void test_released_between_frames(vitreum::Window& window)
{
	std::cout << "[3] soltado entre frames: espera a que acabe el ultimo frame enviado\n";
	bool destroyed = false;
	FrameRig rig(window);
	luxel::Ref<TestResource> res(new TestResource(rig.device, &destroyed));

	CHECK(rig.run_frame());   // frame 0: podria estar usando el recurso
	res = {};                 // se suelta con el frame 0 aun posiblemente en vuelo
	CHECK(!destroyed);

	CHECK(rig.run_frame());   // frame 1: su begin_frame solo espera al frame -1
	CHECK(!destroyed);        // <- el frame 0 todavia puede estar en la GPU

	CHECK(rig.run_frame());   // frame 2: su begin_frame espera al frame 0
	CHECK(destroyed);
}

// 4. Soltado DURANTE un frame: ese mismo frame puede estar usandolo.
static void test_released_during_frame(vitreum::Window& window)
{
	std::cout << "[4] soltado durante un frame: espera a que ese frame termine\n";
	bool destroyed = false;
	FrameRig rig(window);
	luxel::Ref<TestResource> res(new TestResource(rig.device, &destroyed));

	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	res = {};
	CHECK(!destroyed);
	if (frame) { rig.end(*frame); }

	CHECK(rig.run_frame());
	CHECK(!destroyed);

	CHECK(rig.run_frame());
	CHECK(destroyed);
}

// 5. Solicitar huecos de Sampler en el Descriptor de Samplers
static void test_descriptor_set_sampler_slots(vitreum::Window& window)
{
	std::cout << "[5] solicitar huecos de Sampler en el descriptor de samplers\n";
	FrameRig rig(window);

	auto* frame = rig.begin();
	CHECK(frame != nullptr);

	vk::SamplerCreateInfo sampler_info{

	};
	vk::raii::Sampler test_sampler = vk::raii::Sampler(static_cast<luxel::vulkan::VulkanDevice*>(rig.device.get())->logical_device(), sampler_info);
	uint32_t slot1 = static_cast<luxel::vulkan::VulkanDevice*>(rig.device.get())->bindless_table().allocate_sampler_slot(*test_sampler);
	CHECK(slot1 != 0);
	uint32_t slot2 = static_cast<luxel::vulkan::VulkanDevice*>(rig.device.get())->bindless_table().allocate_sampler_slot(*test_sampler);
	CHECK(slot2 != 0 && slot1 != slot2);
	static_cast<luxel::vulkan::VulkanDevice*>(rig.device.get())->bindless_table().free_sampler_slot(slot1);
	uint32_t slot3 = static_cast<luxel::vulkan::VulkanDevice*>(rig.device.get())->bindless_table().allocate_sampler_slot(*test_sampler);
	CHECK(slot3 == slot1);

	if (frame) { rig.end(*frame); }

	CHECK(rig.run_frame());

	CHECK(rig.run_frame());
}

// 6. Crear y soltar Pipeline
static void test_pipeline()
{
	std::cout << "[6] crear y soltar pipeline\n";
	auto device = make_device();
	{
		auto pipeline = static_cast<luxel::vulkan::VulkanDevice*>(device.get())->create_graphics_pipeline({
			.vs_byte_code = shader_vs_spv,
			.ps_byte_code = shader_ps_spv,
			.format = luxel::Format::B8G8R8A8_SRGB
		});
	}
	CHECK(device->ref_count() == 1);
}

// 7. Buffer Storage: tiene hueco bindless y este se devuelve de forma diferida.
static void test_buffer_storage_slot(vitreum::Window& window)
{
	std::cout << "[7] buffer Storage: hueco bindless con liberacion diferida\n";
	FrameRig rig(window);

	const std::vector<float> data(64, 1.0f);
	auto desc = luxel::BufferDescriptor::from_data(data, luxel::BufferUsage::Storage);

	auto b1 = rig.device->create_buffer(desc);
	CHECK(b1->size() == data.size() * sizeof(float));
	CHECK(luxel::has_flag(b1->usage(), luxel::BufferUsage::Storage));
	const uint32_t idx1 = b1->bindless_index();
	CHECK(idx1 != 0);

	b1 = {};   // se encola; el hueco NO debe estar libre todavia

	auto b2 = rig.device->create_buffer(desc);
	const uint32_t idx2 = b2->bindless_index();
	CHECK(idx2 != 0);
	CHECK(idx2 != idx1);   // si fuese igual, el hueco se habria liberado antes de tiempo

	b2 = {};
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());   // ya han pasado los frames en vuelo: ambos huecos libres

	auto b3 = rig.device->create_buffer(desc);
	const uint32_t idx3 = b3->bindless_index();
	CHECK(idx3 == idx1 || idx3 == idx2);   // reutiliza un hueco liberado
}

// 8. Buffer solo Index: sin hueco bindless. Tambien comprueba que soltarlo no
//    deja al device retenido.
static void test_buffer_index_no_slot()
{
	std::cout << "[8] buffer Index: sin hueco bindless y sin retener el device\n";
	auto device = make_device();
	{
		const std::vector<uint16_t> indices{ 0, 1, 2 };
		auto buffer = device->create_buffer(luxel::BufferDescriptor::from_data(indices, luxel::BufferUsage::Index));
		CHECK(buffer->bindless_index() == 0);
		CHECK(buffer->size() == indices.size() * sizeof(uint16_t));
		CHECK(luxel::has_flag(buffer->usage(), luxel::BufferUsage::Index));
		CHECK(!luxel::has_flag(buffer->usage(), luxel::BufferUsage::Storage));
	}
	CHECK(device->ref_count() == 1);
}

// 9. Descriptores invalidos: create_buffer debe lanzar.
static void test_buffer_invalid_descriptors()
{
	std::cout << "[9] create_buffer rechaza descriptores invalidos\n";
	auto device = make_device();

	auto throws = [&](const luxel::BufferDescriptor& desc) {
		try {
			device->create_buffer(desc);
		}
		catch (const std::exception&) {
			return true;
		}
		return false;
	};

	CHECK(throws({ .size = 0, .usage = luxel::BufferUsage::Storage }));
	CHECK(throws({ .size = 16, .usage = luxel::BufferUsage::None }));

	const std::vector<std::byte> too_much(32);
	CHECK(throws({ .size = 16, .usage = luxel::BufferUsage::Storage, .initial_data = too_much }));

	// Y uno valido sin datos iniciales no debe lanzar.
	CHECK(!throws({ .size = 16, .usage = luxel::BufferUsage::Storage }));
	CHECK(device->ref_count() == 1);
}

// 10. Subida inicial por staging. No se puede leer el contenido de vuelta (el
//     buffer no es fuente de copia), asi que se comprueba que no lanza, que los
//     huecos son los esperados y que no quedan referencias colgando; los avisos
//     de validacion (consola) son la parte importante de esta prueba.
static void test_buffer_upload()
{
	std::cout << "[10] subida inicial por staging\n";
	auto device = make_device();
	{
		const std::vector<float> vertices(48, 2.0f);

		// Datos del mismo tamaño que el buffer.
		auto full = device->create_buffer(luxel::BufferDescriptor::from_data(vertices));
		CHECK(full->size() == vertices.size() * sizeof(float));
		CHECK(full->bindless_index() != 0);

		// Datos MAS PEQUEÑOS que el buffer: la copia debe ser del tamaño de los datos.
		auto desc = luxel::BufferDescriptor::from_data(vertices);
		desc.size = desc.initial_data.size() * 4;
		auto partial = device->create_buffer(desc);
		CHECK(partial->size() == desc.size);
		CHECK(partial->bindless_index() != 0);
		CHECK(partial->bindless_index() != full->bindless_index());

		// Index con datos: sin hueco bindless.
		const std::vector<uint32_t> indices{ 0, 1, 2, 2, 1, 3 };
		auto index = device->create_buffer(luxel::BufferDescriptor::from_data(indices, luxel::BufferUsage::Index));
		CHECK(index->bindless_index() == 0);

		// Storage | Index con datos.
		auto both = device->create_buffer(luxel::BufferDescriptor::from_data(indices, luxel::BufferUsage::Storage | luxel::BufferUsage::Index));
		CHECK(both->bindless_index() != 0);
	}
	CHECK(device->ref_count() == 1);
}

// 11. VulkanFrameAllocator aislado: offsets crecientes y alineados a 16, mismo
//     hueco bindless para todo el allocator, reset, desbordamiento y que el
//     destructor devuelve el hueco a la tabla.
static void test_frame_allocator()
{
	std::cout << "[11] VulkanFrameAllocator\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());

	uint32_t first_slot = 0;
	{
		luxel::vulkan::VulkanFrameAllocator allocator(vk_device);
		const std::vector<std::byte> data(64, std::byte{ 0xAB });
		const std::span<const std::byte> bytes(data);

		auto a = allocator.allocate(bytes.first(16));
		auto b = allocator.allocate(bytes.first(20));
		auto c = allocator.allocate(bytes.first(4));
		auto d = allocator.allocate(bytes.first(16));

		CHECK(a.slot_index != 0);
		CHECK(a.slot_index == b.slot_index && b.slot_index == c.slot_index && c.slot_index == d.slot_index);
		CHECK(a.offset == 0);
		CHECK(b.offset == 16);   // 16 ya esta alineado
		CHECK(c.offset == 48);   // 16 + 20 = 36 -> 48
		CHECK(d.offset == 64);   // 48 + 4 = 52 -> 64
		first_slot = a.slot_index;

		// Reset: se vuelve a empezar desde 0 con el mismo hueco.
		allocator.reset_cursor();
		auto e = allocator.allocate(bytes.first(8));
		CHECK(e.offset == 0);
		CHECK(e.slot_index == first_slot);

		// Bloque lleno (desde R2d): justo la capacidad cabe en el bloque 0; un
		// byte mas ya no, y en vez de lanzar salta a un bloque NUEVO (otro hueco
		// bindless, offset 0).
		const std::vector<std::byte> big(luxel::vulkan::k_frame_allocator_capacity, std::byte{ 0 });
		allocator.reset_cursor();
		auto full = allocator.allocate(big);
		CHECK(full.offset == 0);
		CHECK(full.slot_index == first_slot);
		CHECK(allocator.chunk_count() == 1);

		auto next = allocator.allocate(bytes.first(1));
		CHECK(next.offset == 0);
		CHECK(next.slot_index != 0 && next.slot_index != first_slot);
		CHECK(allocator.chunk_count() == 2);

		// Una reserva MAYOR que un bloque si lanza (hay que partir los datos).
		allocator.reset_cursor();
		const std::vector<std::byte> too_big(luxel::vulkan::k_frame_allocator_capacity + 1, std::byte{ 0 });
		bool threw = false;
		try { allocator.allocate(too_big); } catch (const std::runtime_error&) { threw = true; }
		CHECK(threw);

		// Tras la excepcion el allocator sigue siendo usable y no ha cambiado.
		auto after = allocator.allocate(bytes.first(16));
		CHECK(after.offset == 0);
		CHECK(after.slot_index == first_slot);

		// reset_cursor no destruye bloques: el bloque 1 se reutiliza.
		allocator.reset_cursor();
		allocator.allocate(big);
		CHECK(allocator.allocate(bytes.first(1)).slot_index == next.slot_index);
		CHECK(allocator.chunk_count() == 2);
	}

	// El destructor ha devuelto los huecos: un allocator nuevo reutiliza el primero.
	{
		luxel::vulkan::VulkanFrameAllocator allocator(vk_device);
		const std::vector<std::byte> data(16, std::byte{ 0 });
		CHECK(allocator.allocate(data).slot_index == first_slot);
	}

	CHECK(device->ref_count() == 1);
}

// 12. Frame::allocate dentro de frames reales: cada frame empieza en 0 (reset
//     en begin_frame), los dos frames en vuelo usan huecos distintos y las
//     asignaciones de un mismo frame no se solapan.
static void test_frame_allocate(vitreum::Window& window)
{
	std::cout << "[12] Frame::allocate en frames reales\n";
	FrameRig rig(window);
	const std::vector<std::byte> data(100, std::byte{ 0x7F });

	uint32_t slots[2]{};
	for (int i = 0; i < 6; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }

		auto a = frame->allocate(data);
		auto b = frame->allocate(data);
		CHECK(a.offset == 0);               // reset al empezar el frame
		CHECK(b.offset == 112);             // 100 -> 112
		CHECK(a.slot_index == b.slot_index);
		CHECK(a.slot_index != 0);
		slots[i % 2] = a.slot_index;

		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		frame->commands().end_rendering();
		rig.end(*frame);
	}
	CHECK(slots[0] != slots[1]);
}

// 13. Sampler: tiene hueco bindless, distinto por sampler, y se devuelve de
//     forma diferida (igual que el buffer Storage del caso 7).
static void test_sampler_slot(vitreum::Window& window)
{
	std::cout << "[13] sampler: hueco bindless con liberacion diferida\n";
	FrameRig rig(window);

	auto s1 = rig.device->create_sampler({});
	auto s2 = rig.device->create_sampler({ .mag_filter = luxel::SamplerFilter::Nearest,
	                                       .min_filter = luxel::SamplerFilter::Nearest,
	                                       .address_mode_u = luxel::SamplerAddressMode::ClampToEdge });
	const uint32_t idx1 = s1->bindless_index();
	const uint32_t idx2 = s2->bindless_index();
	CHECK(idx1 != 0 && idx2 != 0);
	CHECK(idx1 != idx2);
	CHECK(s2->sampler_desc().mag_filter == luxel::SamplerFilter::Nearest);
	CHECK(s2->sampler_desc().address_mode_u == luxel::SamplerAddressMode::ClampToEdge);

	s1 = {};   // se encola; el hueco NO debe estar libre todavia
	auto s3 = rig.device->create_sampler({});
	const uint32_t idx3 = s3->bindless_index();
	CHECK(idx3 != 0 && idx3 != idx1 && idx3 != idx2);

	s3 = {};
	s2 = {};
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());   // ya han pasado los frames en vuelo: huecos libres

	auto s4 = rig.device->create_sampler({});
	const uint32_t idx4 = s4->bindless_index();
	CHECK(idx4 == idx1 || idx4 == idx2 || idx4 == idx3);   // reutiliza uno liberado
}

// 14. Soltar un sampler no deja al device retenido (la cola lo destruye al
//     soltar el device y no antes de tiempo).
static void test_sampler_releases_device()
{
	std::cout << "[14] sampler: sin retener el device\n";
	auto device = make_device();
	{
		auto sampler = device->create_sampler({});
		CHECK(sampler->bindless_index() != 0);
		CHECK(device->ref_count() == 2);   // nosotros + el sampler
	}
	CHECK(device->ref_count() == 1);
}

// Datos de una textura RGBA8 de w x h (todo a un valor; el contenido no se
// verifica aqui, solo la creacion).
static std::vector<std::byte> make_texture_data(uint32_t w, uint32_t h)
{
	return std::vector<std::byte>(static_cast<size_t>(w) * h * 4, std::byte{ 0x80 });
}

// 15. Textura: hueco bindless propio, liberacion diferida y reutilizacion
//     (igual que los casos 7 y 13). Solo comprueba la creacion (7c): el
//     contenido y el layout se veran cuando exista la subida (7d).
static void test_texture_slot(vitreum::Window& window)
{
	std::cout << "[15] textura: hueco bindless con liberacion diferida\n";
	FrameRig rig(window);

	const auto data = make_texture_data(4, 4);
	const luxel::TextureDescriptor desc{
		.width = 4, .height = 4,
		.format = luxel::Format::R8G8B8A8_SRGB,
		.initial_data = data
	};

	auto t1 = rig.device->create_texture(desc);
	CHECK(t1->width() == 4 && t1->height() == 4);
	CHECK(t1->format() == luxel::Format::R8G8B8A8_SRGB);
	CHECK(t1->mip_levels() == 1);
	CHECK(luxel::has_flag(t1->usage(), luxel::TextureUsage::Sampled));
	const uint32_t idx1 = t1->bindless_index();
	CHECK(idx1 != 0);

	auto t2 = rig.device->create_texture(desc);
	const uint32_t idx2 = t2->bindless_index();
	CHECK(idx2 != 0 && idx2 != idx1);

	t1 = {};   // se encola; el hueco NO debe estar libre todavia
	auto t3 = rig.device->create_texture(desc);
	const uint32_t idx3 = t3->bindless_index();
	CHECK(idx3 != 0 && idx3 != idx1 && idx3 != idx2);

	t2 = {};
	t3 = {};
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());   // ya han pasado los frames en vuelo

	auto t4 = rig.device->create_texture(desc);
	const uint32_t idx4 = t4->bindless_index();
	CHECK(idx4 == idx1 || idx4 == idx2 || idx4 == idx3);   // reutiliza uno liberado
}

// 16. create_texture rechaza descriptores invalidos y no deja el device retenido.
static void test_texture_invalid_descriptors()
{
	std::cout << "[16] create_texture rechaza descriptores invalidos\n";
	auto device = make_device();

	const auto data = make_texture_data(4, 4);
	const luxel::TextureDescriptor valid{
		.width = 4, .height = 4,
		.format = luxel::Format::R8G8B8A8_UNorm,
		.initial_data = data
	};

	auto throws = [&](luxel::TextureDescriptor desc) {
		try {
			device->create_texture(desc);
		}
		catch (const std::exception&) {
			return true;
		}
		return false;
	};

	auto d = valid; d.width = 0;                       CHECK(throws(d));   // ancho 0
	d = valid;      d.height = 0;                      CHECK(throws(d));   // alto 0
	d = valid;      d.format = luxel::Format::Undefined; CHECK(throws(d)); // formato sin tamaño
	d = valid;      d.usage = luxel::TextureUsage::None; CHECK(throws(d)); // sin uso
	d = valid;      d.width = 8;                       CHECK(throws(d));   // datos != 8*4*4
	d = valid;      d.initial_data = {};               CHECK(throws(d));   // sin datos (por ahora)
	d = valid;      d.mip_levels = 4;                  CHECK(throws(d));   // 4x4 solo tiene 3 niveles (hito 9)

	CHECK(!throws(valid));
	CHECK(device->ref_count() == 1);   // ni los fallos ni la textura valida retienen el device
}

// 17. VulkanMemoryBlock aislado: reparto de offsets con alineacion, mismo
//     vk::DeviceMemory para todas las reservas, bloque lleno, reutilizacion y
//     puntero mapeado solo si el tipo es visible y coherente.
static void test_memory_block()
{
	std::cout << "[17] VulkanMemoryBlock\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());

	using enum vk::MemoryPropertyFlagBits;
	constexpr uint64_t k_block_size = 1024 * 1024;
	const vk::MemoryPropertyFlags host_flags = eHostVisible | eHostCoherent;
	const auto mem_props = vk_device.physical_device().getMemoryProperties();

	// Bloque de tipo DeviceLocal. Puede ser visible desde la CPU (GPU integrada),
	// asi que el puntero mapeado debe existir si y solo si el tipo lo permite.
	{
		const uint32_t type = vk_device.find_memory_type(0xFFFFFFFFu, eDeviceLocal);
		const bool expect_mapped = (mem_props.memoryTypes[type].propertyFlags & host_flags) == host_flags;
		luxel::vulkan::VulkanMemoryBlock block(vk_device, k_block_size, type);

		CHECK(block.memory_type_index() == type);
		CHECK((block.mapped() != nullptr) == expect_mapped);

		auto a = block.allocate(256, 16);
		auto b = block.allocate(100, 64);
		auto c = block.allocate(100, 256);   // b termina en 356 -> sube a 512
		CHECK(a.has_value() && b.has_value() && c.has_value());
		if (!a || !b || !c) { return; }

		CHECK(a->offset == 0 && a->size == 256);
		CHECK(b->offset == 256 && b->size == 100);
		CHECK(c->offset == 512 && c->size == 100);
		CHECK(block.memory() != vk::DeviceMemory{});   // un unico vk::DeviceMemory para todas las reservas

		// Lleno: lo que queda libre es menos que el bloque entero.
		CHECK(!block.allocate(k_block_size, 1).has_value());

		block.free(b->offset, b->size);
		block.free(a->offset, a->size);
		block.free(c->offset, c->size);

		// Tras liberar todo, se reutiliza desde el principio.
		auto d = block.allocate(k_block_size, 1);
		CHECK(d.has_value() && d->offset == 0);
		if (d) { block.free(d->offset, d->size); }
	}

	// Bloque visible y coherente: puntero base, punteros = base + offset, y los
	// datos escritos por una reserva no pisan los de la otra.
	{
		const uint32_t type = vk_device.find_memory_type(0xFFFFFFFFu, host_flags);
		luxel::vulkan::VulkanMemoryBlock block(vk_device, k_block_size, type);
		CHECK(block.mapped() != nullptr);

		auto a = block.allocate(64, 16);
		auto b = block.allocate(64, 16);
		CHECK(a.has_value() && b.has_value());
		if (!a || !b) { return; }

		// El bloque ya no devuelve punteros: cada reserva es base + offset.
		std::byte* pa = block.mapped() + a->offset;
		std::byte* pb = block.mapped() + b->offset;
		CHECK(pa == block.mapped());
		CHECK(pb - pa == static_cast<std::ptrdiff_t>(b->offset - a->offset));

		std::memset(pa, 0xAA, 64);
		std::memset(pb, 0x55, 64);
		CHECK(pa[0] == std::byte{ 0xAA } && pa[63] == std::byte{ 0xAA });
		CHECK(pb[0] == std::byte{ 0x55 } && pb[63] == std::byte{ 0x55 });

		block.free(a->offset, a->size);
		block.free(b->offset, b->size);
	}

	CHECK(device->ref_count() == 1);
}

// 18. VulkanMemoryAllocator aislado: reparto dentro de un bloque, buffers e
//     imagenes en bloques distintos, bloque nuevo cuando se llena, recurso
//     mayor que el bloque, reutilizacion tras liberar (first-fit entre
//     bloques) y puntero mapeado en memoria visible.
static void test_memory_allocator()
{
	std::cout << "[18] VulkanMemoryAllocator\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());

	using luxel::vulkan::ResourceKind;
	using enum vk::MemoryPropertyFlagBits;
	constexpr uint64_t k_block = luxel::vulkan::VulkanMemoryAllocator::k_default_block_size;
	auto req = [](uint64_t size, uint64_t alignment) {
		return vk::MemoryRequirements{ .size = size, .alignment = alignment, .memoryTypeBits = 0xFFFFFFFFu };
		};

	const uint32_t type = vk_device.find_memory_type(0xFFFFFFFFu, eDeviceLocal);
	luxel::vulkan::VulkanMemoryAllocator allocator(vk_device);
	CHECK(allocator.block_count() == 0);

	// Dos reservas pequenas comparten el primer bloque.
	auto a = allocator.allocate(req(256, 16), eDeviceLocal, ResourceKind::Buffer);
	auto b = allocator.allocate(req(256, 16), eDeviceLocal, ResourceKind::Buffer);
	CHECK(allocator.block_count() == 1);
	CHECK(a.offset() == 0 && b.offset() == 256);
	CHECK(a.memory() == b.memory());

	// Una imagen del mismo tipo de memoria va a otro bloque (granularidad).
	auto img = allocator.allocate(req(256, 16), eDeviceLocal, ResourceKind::Image);
	CHECK(allocator.block_count() == 2);
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 1);
	CHECK(allocator.block_count(ResourceKind::Image, type) == 1);
	CHECK(img.memory() != a.memory());

	// Rellenamos el resto del primer bloque exactamente: sigue siendo uno.
	auto c = allocator.allocate(req(k_block - 512, 16), eDeviceLocal, ResourceKind::Buffer);
	CHECK(c.offset() == 512 && c.memory() == a.memory());
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 1);

	// Ya no cabe nada mas: aparece un segundo bloque de buffers.
	auto d = allocator.allocate(req(16, 16), eDeviceLocal, ResourceKind::Buffer);
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 2);
	CHECK(d.memory() != a.memory() && d.offset() == 0);

	// Un recurso mayor que el bloque por defecto obtiene un bloque a su medida.
	auto big = allocator.allocate(req(2 * k_block, 16), eDeviceLocal, ResourceKind::Buffer);
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 3);
	CHECK(big.offset() == 0 && big.size() == 2 * k_block);
	CHECK(big.memory() != a.memory() && big.memory() != d.memory());

	// Tras liberar el principio del primer bloque, se reutiliza (first-fit
	// entre bloques: el primero con hueco) y no se crea otro.
	const vk::DeviceMemory first_block_mem = a.memory();
	a.reset();
	b.reset();
	auto e = allocator.allocate(req(256, 16), eDeviceLocal, ResourceKind::Buffer);
	CHECK(e.memory() == first_block_mem && e.offset() == 0);
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 3);

	// Memoria visible y coherente: puntero mapeado = base del bloque + offset.
	const vk::MemoryPropertyFlags host_flags = eHostVisible | eHostCoherent;
	auto h1 = allocator.allocate(req(64, 16), host_flags, ResourceKind::Buffer);
	auto h2 = allocator.allocate(req(64, 16), host_flags, ResourceKind::Buffer);
	CHECK(h1.mapped() != nullptr && h2.mapped() != nullptr);
	CHECK(h2.mapped() - h1.mapped() == static_cast<std::ptrdiff_t>(h2.offset() - h1.offset()));
	std::memset(h1.mapped(), 0x11, 64);
	std::memset(h2.mapped(), 0x22, 64);
	CHECK(h1.mapped()[63] == std::byte{ 0x11 } && h2.mapped()[0] == std::byte{ 0x22 });

	// RAII: al salir del ambito, todas las asignaciones restantes se destruyen
	// automaticamente antes que `allocator` (sin que salte el assert del bloque).
	CHECK(device->ref_count() == 1);
}

// 19. El VulkanDevice tiene su asignador de memoria: es utilizable y el device
//     se destruye sin problemas (los bloques mueren antes que el vk::Device y
//     sin asignaciones vivas, si no saltaria el assert del bloque).
static void test_device_memory_allocator()
{
	std::cout << "[19] VulkanDevice::memory_allocator\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());
	auto& allocator = vk_device.memory_allocator();

	// Los asignadores por frame (host visible) ya han reservado su memoria al
	// crear el device, asi que no parte de cero: hay al menos un bloque.
	const size_t initial_blocks = allocator.block_count();
	CHECK(initial_blocks >= 1);

	const vk::MemoryRequirements req{ .size = 1024, .alignment = 16, .memoryTypeBits = 0xFFFFFFFFu };
	auto a = allocator.allocate(req, vk::MemoryPropertyFlagBits::eDeviceLocal, luxel::vulkan::ResourceKind::Buffer);
	CHECK(static_cast<bool>(a));   // operator bool es explicit: no convierte solo al pasarlo a check()
	const uint32_t type = vk_device.find_memory_type(0xFFFFFFFFu, vk::MemoryPropertyFlagBits::eDeviceLocal);
	CHECK(allocator.block_count(luxel::vulkan::ResourceKind::Buffer, type) >= 1);
	CHECK(allocator.block_count() >= initial_blocks);
	a.reset();
	CHECK(!static_cast<bool>(a));

	// Sin asignaciones vivas el device se destruye al soltar el ultimo Ref.
	CHECK(device->ref_count() == 1);
}

// 20. Muchos buffers pequenos comparten bloques: antes de la sub-asignacion
//     cada buffer hacia su propio vkAllocateMemory y 5000 buffers superaban el
//     minimo garantizado de 4096 asignaciones (maxMemoryAllocationCount). Ahora
//     caben en un unico bloque, y al soltarlos todos el device muere sin que
//     salte el assert de "bloque destruido con asignaciones activas".
static void test_many_small_buffers()
{
	std::cout << "[20] 5000 buffers pequenos en un solo bloque\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());
	auto& allocator = vk_device.memory_allocator();

	// Los asignadores por frame ya tienen su bloque host visible desde la
	// creacion del device: contamos solo los bloques que aparezcan despues.
	const size_t initial_blocks = allocator.block_count();

	constexpr size_t k_count = 5000;
	std::vector<luxel::Ref<luxel::Buffer>> buffers;
	buffers.reserve(k_count);

	// Sin initial_data: la subida por staging espera a la GPU en cada buffer.
	for (size_t i = 0; i < k_count; ++i) {
		buffers.push_back(device->create_buffer({ .size = 64, .usage = luxel::BufferUsage::Index }));
	}

	CHECK(buffers.size() == k_count);
	// 5000 buffers, como mucho un vkAllocateMemory nuevo (cero si comparten
	// bloque con los de los frames, p. ej. en una GPU integrada).
	const size_t blocks_after_creation = allocator.block_count();
	CHECK(blocks_after_creation - initial_blocks <= 1);

	// Todos siguen siendo buffers validos y distintos.
	CHECK(buffers.front()->size() == 64 && buffers.back()->size() == 64);
	CHECK(buffers.front().get() != buffers.back().get());

	// Soltarlos encola 5000 destrucciones; el device las vacia al morir.
	// (El vector va declarado despues del device: muere antes.)
	buffers.clear();
	CHECK(allocator.block_count() == blocks_after_creation);   // los bloques de tamano normal no se devuelven a Vulkan
}

// 21. VulkanMemoryAllocator::trim: no toca los bloques con reservas vivas;
//     cuando todo se libera, destruye los bloques gigantes y los vacios
//     redundantes, y conserva un unico bloque vacio de tamano estandar para
//     reutilizarlo.
static void test_memory_allocator_trim()
{
	std::cout << "[21] VulkanMemoryAllocator::trim\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());

	using luxel::vulkan::ResourceKind;
	constexpr uint64_t k_block = luxel::vulkan::VulkanMemoryAllocator::k_default_block_size;
	auto req = [](uint64_t size) {
		return vk::MemoryRequirements{ .size = size, .alignment = 16, .memoryTypeBits = 0xFFFFFFFFu };
	};
	const auto flags = vk::MemoryPropertyFlagBits::eDeviceLocal;
	const uint32_t type = vk_device.find_memory_type(0xFFFFFFFFu, flags);

	luxel::vulkan::VulkanMemoryAllocator allocator(vk_device);

	// Dos bloques estandar llenos y uno gigante.
	auto a   = allocator.allocate(req(k_block), flags, ResourceKind::Buffer);
	auto b   = allocator.allocate(req(k_block), flags, ResourceKind::Buffer);
	auto big = allocator.allocate(req(2 * k_block), flags, ResourceKind::Buffer);
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 3);

	// Con todo en uso, trim no destruye nada.
	allocator.trim();
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 3);

	// Se libera solo el gigante: desaparece; los estandar llenos se quedan.
	big.reset();
	allocator.trim();
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 2);

	// Se libera todo: sobra un bloque estandar vacio, se conserva uno.
	a.reset();
	b.reset();
	allocator.trim();
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 1);

	// Trim es idempotente y el bloque conservado se reutiliza sin crear otro.
	allocator.trim();
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 1);
	auto c = allocator.allocate(req(256), flags, ResourceKind::Buffer);
	CHECK(allocator.block_count(ResourceKind::Buffer, type) == 1);
	CHECK(c.offset() == 0);

	CHECK(device->ref_count() == 1);
}

// 22. Un buffer con datos iniciales mayores que un bloque pasa por un staging
//     gigante (su propio bloque host visible). create_buffer llama a trim() al
//     terminar la subida, asi que ese bloque no se queda reservado.
static void test_big_upload_trims_staging()
{
	std::cout << "[22] subida grande: el bloque del staging se libera\n";
	auto device = make_device();
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(device.get());
	auto& allocator = vk_device.memory_allocator();

	using luxel::vulkan::ResourceKind;
	using enum vk::MemoryPropertyFlagBits;
	const uint32_t host_type  = vk_device.find_memory_type(0xFFFFFFFFu, eHostVisible | eHostCoherent);
	const uint32_t local_type = vk_device.find_memory_type(0xFFFFFFFFu, eDeviceLocal);
	const size_t host_before  = allocator.block_count(ResourceKind::Buffer, host_type);

	const std::vector<std::byte> data(luxel::vulkan::VulkanMemoryAllocator::k_default_block_size + 4096, std::byte{ 0x5A });
	auto buffer = device->create_buffer(luxel::BufferDescriptor::from_data(std::span<const std::byte>(data), luxel::BufferUsage::Storage));
	CHECK(buffer->size() == data.size());
	CHECK(allocator.block_count(ResourceKind::Buffer, local_type) >= 1);

	// En una GPU integrada ambos tipos coinciden y el bloque del buffer cuenta aqui.
	if (host_type != local_type) {
		CHECK(allocator.block_count(ResourceKind::Buffer, host_type) == host_before);
	}
}

// 23. Un pipeline por cada BlendMode. test_1 solo usa uno; aqui se crean los
//     cuatro para que la validacion revise todas las combinaciones de factores.
//     Un error de validacion no hace fallar el CHECK: sale por consola, asi que
//     hay que mirar que no aparezca ningun "ERROR"/"WARNING" despues de "[23]".
static void test_pipeline_blend_modes()
{
	std::cout << "[23] un pipeline por cada BlendMode\n";
	auto device = make_device();

	constexpr luxel::BlendMode modes[] = {
		luxel::BlendMode::Opaque,
		luxel::BlendMode::Alpha,
		luxel::BlendMode::PremultipliedAlpha,
		luxel::BlendMode::Additive
	};

	for (const auto mode : modes) {
		bool created = false;
		try {
			auto pipeline = device->create_graphics_pipeline({
				.vs_byte_code = shader_vs_spv,
				.ps_byte_code = shader_ps_spv,
				.format       = luxel::Format::B8G8R8A8_SRGB,
				.blend_mode   = mode
			});
			created = static_cast<bool>(pipeline);
		}
		catch (const std::exception& e) {
			std::cout << "  excepcion: " << e.what() << "\n";
		}
		CHECK(created);
	}
	CHECK(device->ref_count() == 1);
}

// 24. Frame::allocate por encima de 1 MB en frames reales (R2d): 3 MB en un
//     frame ocupan 3 bloques (3 huecos distintos, cada uno desde el offset 0)
//     y no lanza. Los frames siguientes reutilizan esos bloques.
static void test_frame_allocate_grows(vitreum::Window& window)
{
	std::cout << "[24] Frame::allocate crece por bloques\n";
	FrameRig rig(window);
	const std::vector<std::byte> half(luxel::k_frame_allocation_max_size / 2, std::byte{ 0x11 });

	for (int i = 0; i < 4; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }

		std::vector<luxel::BufferAllocation> allocations;
		bool threw = false;
		try {
			for (int k = 0; k < 6; ++k) {   // 6 x 512 KB = 3 MB
				allocations.push_back(frame->allocate(half));
			}
		}
		catch (const std::exception& e) {
			threw = true;
			std::cout << "  excepcion: " << e.what() << "\n";
		}
		CHECK(!threw);

		if (allocations.size() == 6) {
			// Dos mitades por bloque: (0, 512K), (0, 512K), (0, 512K).
			CHECK(allocations[0].slot_index == allocations[1].slot_index);
			CHECK(allocations[2].slot_index == allocations[3].slot_index);
			CHECK(allocations[4].slot_index == allocations[5].slot_index);
			CHECK(allocations[0].slot_index != allocations[2].slot_index);
			CHECK(allocations[2].slot_index != allocations[4].slot_index);
			CHECK(allocations[0].offset == 0 && allocations[2].offset == 0 && allocations[4].offset == 0);
			CHECK(allocations[1].offset == half.size());
		}

		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 25. Renderer2D con un lote que no cabe en una reserva (R2d): 40.000 quads
//     se dibujan en 3 draws (16.384 + 16.384 + 7.232), en capas mezcladas, sin
//     avisos de validacion (mirar la consola tras "[25]"). Y begin/draw_quad/end
//     fuera de orden lanzan logic_error.
static void test_renderer2d_big_batch(vitreum::Window& window)
{
	std::cout << "[25] Renderer2D: 40.000 quads en 3 draws\n";
	FrameRig rig(window);
	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());

	CHECK(luxel::Renderer2D::k_max_quads_per_draw == 16384);

	for (int i = 0; i < 3; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }

		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		r2d.begin(*frame, luxel::math::Matrix4x4::Identity());
		for (int q = 0; q < 40000; ++q) {
			r2d.draw_quad({
				.position = { -1.0f + (q % 200) * 0.01f, -1.0f + (q / 200) * 0.01f },
				.size     = { 0.008f, 0.008f },
				.layer    = (q * 7) % 5   // capas mezcladas: obliga a reordenar
			});
		}
		r2d.end();
		frame->commands().end_rendering();
		rig.end(*frame);

		CHECK(r2d.last_batch_quad_count() == 40000);
		CHECK(r2d.last_batch_draw_count() == 3);
	}

	// Uso fuera de orden.
	auto expect_logic_error = [](auto&& action) {
		try { action(); } catch (const std::logic_error&) { return true; }
		return false;
	};
	CHECK(expect_logic_error([&] { r2d.draw_quad({}); }));   // sin begin
	CHECK(expect_logic_error([&] { r2d.end(); }));           // sin begin

	auto* frame = rig.begin();
	if (frame != nullptr)
	{
		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		r2d.begin(*frame, luxel::math::Matrix4x4::Identity());
		CHECK(expect_logic_error([&] { r2d.begin(*frame, luxel::math::Matrix4x4::Identity()); }));   // doble begin
		r2d.end();   // lote vacio: no dibuja nada
		CHECK(r2d.last_batch_draw_count() == 0);
		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 26. Dos lotes en el mismo frame (R4a): el mundo con begin y encima la UI con
//     begin_ui, sin avisos de validacion. begin_ui con un tamano no positivo
//     lanza invalid_argument y NO deja un lote abierto.
static void test_renderer2d_ui_batch(vitreum::Window& window)
{
	std::cout << "[26] Renderer2D: lote de mundo + lote de UI\n";
	FrameRig rig(window);
	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());

	auto expect_invalid_argument = [](auto&& action) {
		try { action(); } catch (const std::invalid_argument&) { return true; }
		return false;
	};

	for (int i = 0; i < 3; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }

		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });

		r2d.begin(*frame, luxel::math::Matrix4x4::Identity());
		r2d.draw_quad({ .size = { 1.0f, 1.0f } });
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 1);

		CHECK(expect_invalid_argument([&] { r2d.begin_ui(*frame, 0.0f, 480.0f); }));
		CHECK(expect_invalid_argument([&] { r2d.begin_ui(*frame, 640.0f, -1.0f); }));

		r2d.begin_ui(*frame, 640.0f, 480.0f);   // si lo anterior dejase el lote abierto, esto lanzaria
		r2d.draw_quad({ .position = { 60.0f, 30.0f }, .size = { 100.0f, 40.0f } });
		r2d.draw_quad({ .position = { 60.0f, 80.0f }, .size = { 100.0f, 40.0f }, .rotation = 0.2f });
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 2);
		CHECK(r2d.last_batch_draw_count() == 1);

		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 27. Rectangulos redondeados (R4b): 40.000 con radios distintos y sprites sin
//     estilo mezclados, en capas alternas = 3 draws, cada uno con su tabla de
//     estilos, sin avisos de validacion. Radios absurdos se aceptan (se limitan)
//     y draw_rounded_rect fuera de begin/end lanza logic_error.
static void test_renderer2d_rounded_rects(vitreum::Window& window)
{
	std::cout << "[27] Renderer2D: 40.000 rectangulos redondeados\n";
	FrameRig rig(window);
	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());

	bool threw = false;
	try { r2d.draw_rounded_rect({}); } catch (const std::logic_error&) { threw = true; }
	CHECK(threw);

	for (int i = 0; i < 3; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }

		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		for (int q = 0; q < 40000; ++q)
		{
			const luxel::math::Vector2f at{ (q % 200) * 3.2f, (q / 200) * 2.4f };
			if (q % 4 == 0) {
				r2d.draw_quad({ .position = at, .size = { 3.0f, 2.0f }, .layer = q % 3 });
			}
			else {
				r2d.draw_rounded_rect({ .top_left = at, .size = { 3.0f, 2.0f }, .corner_radius = q * 0.00002f, .layer = q % 3 });
			}
		}
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 40000);
		CHECK(r2d.last_batch_draw_count() == 3);

		// Radios fuera de rango y tamanos raros: no lanzan ni dan avisos.
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		r2d.draw_rounded_rect({ .top_left = { 10, 10 }, .size = { 100, 40 }, .corner_radius = 1000.0f });
		r2d.draw_rounded_rect({ .top_left = { 10, 60 }, .size = { 100, 40 }, .corner_radius = -5.0f });
		r2d.draw_rounded_rect({ .top_left = { 10, 110 }, .size = { 0, 0 }, .corner_radius = 8.0f });
		r2d.end();
		CHECK(r2d.last_batch_draw_count() == 1);

		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 28. Bordes (R4c): grosores normales, finisimos, negativos y mayores que el
//     rectangulo, con relleno opaco y transparente; sin avisos de validacion.
//     El aspecto se ve en test_1.
static void test_renderer2d_borders(vitreum::Window& window)
{
	std::cout << "[28] Renderer2D: bordes\n";
	FrameRig rig(window);
	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());

	const float thicknesses[] = { 0.0f, 0.5f, 1.0f, 4.0f, -3.0f, 1000.0f };

	for (int i = 0; i < 3; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }

		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		float y = 10.0f;
		for (const float thickness : thicknesses)
		{
			r2d.draw_rounded_rect({ .top_left = { 10, y }, .size = { 100, 40 }, .corner_radius = 8.0f,
			                        .border_thickness = thickness, .border_color = { 1, 0, 0, 1 } });
			r2d.draw_rounded_rect({ .top_left = { 120, y }, .size = { 100, 40 }, .corner_radius = 8.0f,
			                        .color = { 0, 0, 0, 0 }, .border_thickness = thickness, .border_color = { 1, 1, 1, 0.5f } });
			y += 50.0f;
		}
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 12);
		CHECK(r2d.last_batch_draw_count() == 1);
		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 29. Recorte (R4d): los quads de fuera no se envian, los anidados se
//     intersecan, funciona en el mundo y en la UI, y push/pop descuadrados
//     lanzan logic_error sin dejar el lote abierto. Sin avisos de validacion.
static void test_renderer2d_clip(vitreum::Window& window)
{
	std::cout << "[29] Renderer2D: recorte\n";
	FrameRig rig(window);
	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());

	auto expect_logic_error = [](auto&& action) {
		try { action(); } catch (const std::logic_error&) { return true; }
		return false;
	};
	CHECK(expect_logic_error([&] { r2d.push_clip_rect({}, {}); }));   // sin begin
	CHECK(expect_logic_error([&] { r2d.pop_clip_rect(); }));

	for (int i = 0; i < 3; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }
		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });

		// Lista de 1.000 filas de 40 px en un hueco de 300 (de y = 20 a 320),
		// desplazada media fila: asoman 8 (la fila 7 empieza en 280 y la 8, en 320,
		// ya esta fuera). Cada una, un rectangulo y un sprite.
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		r2d.push_clip_rect({ 20, 20 }, { 200, 300 });
		for (int row = 0; row < 1000; ++row) {
			const float y = row * 40.0f;
			r2d.draw_rounded_rect({ .top_left = { 20, y }, .size = { 200, 38 }, .corner_radius = 6.0f, .layer = row % 2 });
			r2d.draw_quad({ .position = { 40, y + 19 }, .size = { 20, 20 }, .rotation = 0.3f, .layer = 2 });
		}
		// Anidado que no se toca con el de fuera: nada.
		r2d.push_clip_rect({ 400, 20 }, { 50, 50 });
		r2d.draw_quad({ .position = { 410, 30 }, .size = { 20, 20 } });
		r2d.pop_clip_rect();
		r2d.pop_clip_rect();
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 16);
		CHECK(r2d.last_batch_draw_count() == 1);

		// En el mundo (+Y arriba): el hueco va de y = 0.5 hacia ABAJO hasta -0.5.
		r2d.begin(*frame, luxel::math::Matrix4x4::Identity());
		r2d.push_clip_rect({ -0.5f, 0.5f }, { 1.0f, 1.0f });
		r2d.draw_quad({ .position = { 0.0f, -0.4f }, .size = { 0.1f, 0.1f } });   // dentro
		r2d.draw_quad({ .position = { 0.0f, 0.9f }, .size = { 0.1f, 0.1f } });    // fuera, por arriba
		r2d.pop_clip_rect();
		CHECK(expect_logic_error([&] { r2d.pop_clip_rect(); }));   // pop de mas
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 1);

		// Un push sin pop: end() lanza, pero cierra el lote, y el siguiente
		// empieza sin recorte.
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		r2d.push_clip_rect({ 0, 0 }, { 1, 1 });
		CHECK(expect_logic_error([&] { r2d.end(); }));
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		r2d.draw_quad({ .position = { 300, 300 }, .size = { 10, 10 } });
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 1);

		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 30. BitmapFont por glifo (T5b): atlas de 16x8 con tres letras ('?', 'A' y 'g', mas
//     el espacio sin dibujo). Se busca bien, los datos llegan al Glyph (UV, bearing,
//     size), los descriptores rotos lanzan, la rejilla de siempre sigue igual
//     (baseline 0, el espacio sin dibujo) y draw_text salta lo que no se dibuja.
static void test_bitmap_font_packed(vitreum::Window& window)
{
	std::cout << "[30] BitmapFont por glifo\n";
	FrameRig rig(window);

	const std::vector<std::byte> pixels(16 * 8 * 4, std::byte{ 0xFF });
	const std::vector<luxel::BitmapFontGlyph> glyphs{
		{ .codepoint = U' ', .advance = 3.0f },
		{ .codepoint = U'?', .x = 1, .y = 1, .width = 4, .height = 6, .left = 0.0f, .top = -6.0f, .advance = 5.0f },
		{ .codepoint = U'A', .x = 6, .y = 1, .width = 4, .height = 6, .left = 0.5f, .top = -6.0f, .advance = 5.5f },
		{ .codepoint = U'g', .x = 11, .y = 0, .width = 5, .height = 8, .left = -1.0f, .top = -5.0f, .advance = 4.0f },
	};
	const luxel::BitmapFontPackedDescriptor valid{
		.atlas_width = 16, .atlas_height = 8, .atlas_pixels = pixels,
		.glyphs = glyphs, .ascent = 7.0f, .line_height = 9.0f
	};

	const luxel::BitmapFont font(*rig.device, valid);
	CHECK(font.baseline() == 7.0f && font.line_height() == 9.0f);
	CHECK(font.has_glyph(U'A') && font.has_glyph(U' ') && !font.has_glyph(U'B'));
	const auto& a = font.glyph(U'A');
	CHECK(a.uv_min.nearlyEquals({ 6.0f / 16.0f, 1.0f / 8.0f }) && a.uv_max.nearlyEquals({ 10.0f / 16.0f, 7.0f / 8.0f }));
	CHECK(a.bearing.nearlyEquals({ 0.5f, -6.0f }) && a.size.nearlyEquals({ 4.0f, 6.0f }) && a.advance == 5.5f);
	CHECK(font.glyph(U' ').size.nearlyEquals({ 0.0f, 0.0f }));
	CHECK(&font.glyph(U'B') == &font.glyph(U'?'));            // lo que falta = fallback
	CHECK(font.measure(u8"Ag A") == 5.5f + 4.0f + 3.0f + 5.5f);

	auto throws = [&](luxel::BitmapFontPackedDescriptor desc) {
		try { luxel::BitmapFont f(*rig.device, desc); }
		catch (const std::invalid_argument&) { return true; }
		return false;
	};
	auto d = valid; d.atlas_pixels = std::span(pixels).first(10);   CHECK(throws(d));   // no es RGBA8 de 16x8
	d = valid;      d.glyphs = {};                                   CHECK(throws(d));   // sin glifos
	d = valid;      d.line_height = 0.0f;                            CHECK(throws(d));
	d = valid;      d.fallback = U'#';                               CHECK(throws(d));   // no lo tiene
	{
		auto unordered = glyphs; std::swap(unordered[1], unordered[2]);
		d = valid; d.glyphs = unordered;                             CHECK(throws(d));
		auto repeated = glyphs; repeated[2].codepoint = U'?';
		d = valid; d.glyphs = repeated;                              CHECK(throws(d));
		auto outside = glyphs; outside[3].x = 12;                    // 12 + 5 > 16
		d = valid; d.glyphs = outside;                               CHECK(throws(d));
	}

	// La rejilla: 2 celdas de 8x8 desde el espacio.
	const std::vector<float> advances{ 3.0f, 6.0f };
	const luxel::BitmapFont grid(*rig.device, luxel::BitmapFontDescriptor{
		.atlas_width = 16, .atlas_height = 8, .atlas_pixels = pixels,
		.cell_width = 8, .cell_height = 8, .columns = 2, .padding = 1,
		.first_codepoint = U' ', .advances = advances, .line_height = 8.0f, .fallback = U'!'
	});
	CHECK(grid.baseline() == 0.0f);
	CHECK(grid.glyph(U' ').size.nearlyEquals({ 0.0f, 0.0f }));
	CHECK(grid.glyph(U'!').size.nearlyEquals({ 8.0f, 8.0f }) && grid.glyph(U'!').bearing.nearlyEquals({ -1.0f, -1.0f }));
	CHECK(&grid.glyph(U'z') == &grid.glyph(U'!'));

	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());
	for (int i = 0; i < 3; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }
		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		r2d.begin_ui(*frame, 640.0f, 480.0f);
		r2d.draw_text(font, u8"Ag A\ng", { 10.0f, 10.0f }, 18.0f);   // 4 con dibujo, 1 espacio, 1 salto
		r2d.draw_text(grid, u8"! !", { 10.0f, 60.0f }, 16.0f);
		r2d.end();
		CHECK(r2d.last_batch_quad_count() == 4 + 2);
		frame->commands().end_rendering();
		rig.end(*frame);
	}
}

// 31. Textura de profundidad (R5a): sin datos, sin hueco bindless y con
//     destruccion diferida. D24S8 puede no existir en la GPU (AMD): en ese caso
//     create_texture debe lanzar, y debe crearse si la GPU lo soporta.
static void test_depth_texture(vitreum::Window& window)
{
	std::cout << "[31] textura de profundidad\n";
	FrameRig rig(window);
	auto& vk_device = *static_cast<luxel::vulkan::VulkanDevice*>(rig.device.get());
	const uint32_t base_refs = rig.device->ref_count();

	try {
		auto depth = rig.device->create_texture({
			.width = 640, .height = 480,
			.format = luxel::Format::D32_Float,
			.usage = luxel::TextureUsage::DepthAttachment
		});
		CHECK(depth->width() == 640 && depth->height() == 480);
		CHECK(depth->format() == luxel::Format::D32_Float);
		CHECK(depth->usage() == luxel::TextureUsage::DepthAttachment);
		CHECK(depth->bindless_index() == 0);   // nadie la muestrea: sin hueco
		CHECK(rig.run_frame());
	}
	catch (const std::exception& e) {
		std::cout << "     excepcion: " << e.what() << "\n";
		CHECK(!"D32_Float como DepthAttachment debe poder crearse");
		return;
	}

	const auto props = vk_device.physical_device().getFormatProperties(vk::Format::eD24UnormS8Uint);
	const bool d24_supported = static_cast<bool>(props.optimalTilingFeatures & vk::FormatFeatureFlagBits::eDepthStencilAttachment);
	bool d24_created = false;
	try {
		auto depth = rig.device->create_texture({
			.width = 64, .height = 64,
			.format = luxel::Format::D24_UNorm_S8_UInt,
			.usage = luxel::TextureUsage::DepthAttachment
		});
		d24_created = depth->bindless_index() == 0;
	}
	catch (const std::runtime_error&) {
		d24_created = false;
	}
	CHECK(d24_created == d24_supported);
	std::cout << "     D24S8 " << (d24_supported ? "soportado" : "no soportado") << " en esta GPU\n";

	CHECK(rig.run_frame());
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());   // ya se han destruido las encoladas
	CHECK(rig.device->ref_count() == base_refs);   // las texturas ya no retienen el device
}

// 32. create_texture con las reglas de R5a (validate_texture_descriptor).
static void test_depth_texture_invalid_descriptors()
{
	std::cout << "[32] create_texture: reglas de color y profundidad\n";
	auto device = make_device();

	const auto data = make_texture_data(4, 4);   // 4*4*4 bytes
	const luxel::TextureDescriptor depth{
		.width = 4, .height = 4,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	};
	const luxel::TextureDescriptor color{
		.width = 4, .height = 4,
		.format = luxel::Format::R8G8B8A8_UNorm,
		.usage = luxel::TextureUsage::Sampled,
		.initial_data = data
	};

	auto throws = [&](luxel::TextureDescriptor desc) {
		try {
			device->create_texture(desc);
		}
		catch (const std::exception&) {
			return true;
		}
		return false;
	};

	using enum luxel::TextureUsage;
	auto d = depth; d.initial_data = data;                  CHECK(throws(d));   // profundidad con datos
	d = depth;      d.format = luxel::Format::R8G8B8A8_UNorm; CHECK(throws(d)); // profundidad con formato de color
	d = depth;      d.width = 0;                            CHECK(throws(d));
	d = depth;      d.mip_levels = 2;                       CHECK(throws(d));
	d = depth;      d.usage = Sampled | DepthAttachment;    CHECK(throws(d));   // no se combinan (aun)
	d = color;      d.format = luxel::Format::D32_Float;    CHECK(throws(d));   // muestreada con formato de profundidad
	d = color;      d.usage = None;                         CHECK(throws(d));

	CHECK(!throws(depth));
	CHECK(!throws(color));
	CHECK(device->ref_count() == 1);   // ni los fallos ni las validas retienen el device
}

// 33. create_graphics_pipeline con profundidad y culling (R5b).
static void test_depth_pipeline_descriptors()
{
	std::cout << "[33] pipeline con profundidad: descriptores\n";
	auto device = make_device();

	const luxel::GraphicsPipelineDescriptor valid{
		.vs_byte_code = shader_vs_spv,
		.ps_byte_code = shader_ps_spv,
		.format = luxel::Format::B8G8R8A8_SRGB,
		.cull_mode = luxel::CullMode::Back,
		.depth_format = luxel::Format::D32_Float,
		.depth_test = true,
		.depth_write = true,
		.depth_compare = luxel::CompareOp::Less
	};

	auto throws = [&](luxel::GraphicsPipelineDescriptor desc) {
		try {
			device->create_graphics_pipeline(desc);
		}
		catch (const std::exception&) {
			return true;
		}
		return false;
	};

	auto d = valid; d.depth_format = luxel::Format::Undefined;      CHECK(throws(d));   // test sin formato
	d = valid;      d.depth_format = luxel::Format::B8G8R8A8_SRGB;  CHECK(throws(d));   // color como profundidad
	d = valid;      d.depth_test = false;                           CHECK(throws(d));   // escribir sin test
	d = valid;      d.depth_write = false;                          CHECK(!throws(d));  // test sin escribir (p. ej. transparentes)
	d = valid;      d.depth_test = false; d.depth_write = false;    CHECK(!throws(d));  // formato sin usarlo
	d = valid;      d.depth_format = luxel::Format::Undefined;
	                d.depth_test = false; d.depth_write = false;    CHECK(!throws(d));  // como hasta ahora
	for (auto op : { luxel::CompareOp::Never, luxel::CompareOp::Less, luxel::CompareOp::Equal,
	                 luxel::CompareOp::LessEqual, luxel::CompareOp::Greater, luxel::CompareOp::NotEqual,
	                 luxel::CompareOp::GreaterEqual, luxel::CompareOp::Always })
	{
		d = valid; d.depth_compare = op;                            CHECK(!throws(d));
	}
	for (auto cull : { luxel::CullMode::None, luxel::CullMode::Back, luxel::CullMode::Front })
	{
		d = valid; d.cull_mode = cull;                              CHECK(!throws(d));
	}

	CHECK(!throws(valid));
	CHECK(device->ref_count() == 1);
}

// 34. Pasadas con profundidad (R5b): la misma textura en varios frames
//     seguidos (dos frames en vuelo => la barrera debe esperar al anterior;
//     ejecutar con VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true y
//     VK_KHRONOS_VALIDATION_SYNCVAL_SUBMIT_TIME_VALIDATION=true para comprobarlo:
//     sin la segunda, los peligros ENTRE envíos no se miran),
//     tamaño incorrecto, uso incorrecto y pipelines que no casan con la pasada.
static void test_depth_pass(vitreum::Window& window)
{
	std::cout << "[34] pasadas con profundidad\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();

	auto make_depth = [&](uint32_t w, uint32_t h) {
		return rig.device->create_texture({
			.width = w, .height = h,
			.format = luxel::Format::D32_Float,
			.usage = luxel::TextureUsage::DepthAttachment
		});
	};
	auto depth = make_depth(extent.width, extent.height);

	auto pipeline_3d = rig.device->create_graphics_pipeline({
		.vs_byte_code = shader_vs_spv,
		.ps_byte_code = shader_ps_spv,
		.format = rig.swapchain->color_format(),
		.cull_mode = luxel::CullMode::Back,
		.depth_format = luxel::Format::D32_Float,
		.depth_test = true,
		.depth_write = true
	});
	auto pipeline_2d = rig.device->create_graphics_pipeline({
		.vs_byte_code = shader_vs_spv,
		.ps_byte_code = shader_ps_spv,
		.format = rig.swapchain->color_format()
	});

	// Varios frames con la misma textura de profundidad.
	int frames = 0;
	for (int i = 0; i < 5; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }
		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f }, .depth = depth.get() });
		frame->commands().bind_pipeline(*pipeline_3d);
		frame->commands().end_rendering();
		rig.end(*frame);
		++frames;
	}
	CHECK(frames == 5);

	// Errores que se detectan en la CPU, sin grabar nada a medias.
	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame != nullptr)
	{
		auto& cmd = frame->commands();

		auto half_width = make_depth(extent.width / 2, extent.height);
		bool threw = false;
		try { cmd.begin_rendering({ .clear = {}, .depth = half_width.get() }); }
		catch (const std::invalid_argument&) { threw = true; }
		CHECK(threw);   // tamaño distinto de la swapchain

		const auto data = make_texture_data(extent.width, extent.height);
		auto color = rig.device->create_texture({
			.width = extent.width, .height = extent.height,
			.format = luxel::Format::R8G8B8A8_UNorm,
			.initial_data = data
		});
		threw = false;
		try { cmd.begin_rendering({ .clear = {}, .depth = color.get() }); }
		catch (const std::invalid_argument&) { threw = true; }
		CHECK(threw);   // no es DepthAttachment

		// Pasada con profundidad y pipeline sin ella (como los de Renderer2D).
		cmd.begin_rendering({ .clear = {}, .depth = depth.get() });
		threw = false;
		try { cmd.bind_pipeline(*pipeline_2d); }
		catch (const std::logic_error&) { threw = true; }
		CHECK(threw);
		cmd.end_rendering();

		// Pasada sin profundidad y pipeline con ella.
		cmd.begin_rendering({ .clear = {} });
		threw = false;
		try { cmd.bind_pipeline(*pipeline_3d); }
		catch (const std::logic_error&) { threw = true; }
		CHECK(threw);
		cmd.bind_pipeline(*pipeline_2d);   // este sí casa
		cmd.end_rendering();

		rig.end(*frame);
	}

	// Al redimensionar, la aplicación crea otra y suelta la vieja (diferida).
	depth = make_depth(extent.width, extent.height);
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());
	CHECK(rig.run_frame());
}


// 35. Dos pasadas en el mismo frame (R5d): la escena 3D (limpia color, con
//     profundidad) y encima el HUD (carga el color, sin profundidad). Comprueba
//     que se puede grabar sin errores; que la barrera de color ordene las dos
//     pasadas no lo ve ni la validación de sincronización (vulkan_color_barrier.h).
static void test_two_passes_load(vitreum::Window& window)
{
	std::cout << "[35] dos pasadas: 3D (Clear) + HUD (Load)\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();
	auto depth = rig.device->create_texture({
		.width = extent.width, .height = extent.height,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	});

	int frames = 0;
	for (int i = 0; i < 5; ++i)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }
		auto& cmd = frame->commands();
		cmd.begin_rendering({ .clear = { 0.1f, 0.2f, 0.3f, 1.0f }, .depth = depth.get() });
		cmd.end_rendering();
		cmd.begin_rendering({ .clear = {}, .color_load = luxel::LoadOp::Load });
		cmd.end_rendering();
		rig.end(*frame);
		++frames;
	}
	CHECK(frames == 5);
}
static void test_mesh();   // caso 36, definido al final
static void test_renderer3d(vitreum::Window& window);   // caso 37
static void test_renderer3d_materials(vitreum::Window& window);   // caso 38
static void test_mip_levels();   // caso 39
static void test_mip_generation(vitreum::Window& window);   // caso 40
static void test_sampler_anisotropy(vitreum::Window& window);   // caso 41
static void test_renderer3d_sprites(vitreum::Window& window);   // caso 42
static void test_renderer3d_fog(vitreum::Window& window);   // caso 43
static void test_renderer3d_two_sided(vitreum::Window& window);   // caso 44

int main()
{
	test_not_destroyed_immediately();
	test_device_destroyed_by_last_resource();

	vitreum::Window window;
	if (!window.create({ "test_deferred", { 640, 480 } })) {
		std::cout << "No se pudo crear la ventana\n";
		return 2;
	}

	test_released_between_frames(window);
	test_released_during_frame(window);

	test_descriptor_set_sampler_slots(window);
	test_pipeline();
	test_pipeline_blend_modes();

	test_buffer_storage_slot(window);
	test_buffer_index_no_slot();
	test_buffer_invalid_descriptors();
	test_buffer_upload();

	test_frame_allocator();
	test_frame_allocate(window);

	test_sampler_slot(window);
	test_sampler_releases_device();

	test_texture_slot(window);
	test_texture_invalid_descriptors();

	test_memory_block();
	test_memory_allocator();
	test_device_memory_allocator();
	test_many_small_buffers();
	test_memory_allocator_trim();
	test_big_upload_trims_staging();

	test_frame_allocate_grows(window);
	test_renderer2d_big_batch(window);
	test_renderer2d_ui_batch(window);
	test_renderer2d_rounded_rects(window);
	test_renderer2d_borders(window);
	test_renderer2d_clip(window);
	test_bitmap_font_packed(window);

	test_depth_texture(window);
	test_depth_texture_invalid_descriptors();
	test_depth_pipeline_descriptors();
	test_depth_pass(window);
	test_two_passes_load(window);

	test_mesh();
	test_renderer3d(window);
	test_renderer3d_materials(window);

	test_mip_levels();
	test_mip_generation(window);
	test_sampler_anisotropy(window);

	test_renderer3d_sprites(window);
	test_renderer3d_fog(window);
	test_renderer3d_two_sided(window);

	std::cout << (g_failures == 0 ? "\nTODO OK\n" : "\nHAY FALLOS\n");
	return g_failures == 0 ? 0 : 1;
}

// 36. luxel_3d::Mesh (R5f-1): sube vértices (Storage, con hueco bindless) e
//     índices uint32 (Index, sin hueco); rechaza mallas mal hechas antes de
//     crear nada; moverla no duplica referencias y al soltarla no retiene el
//     device.
static void test_mesh()
{
	std::cout << "[36] luxel_3d::Mesh\n";
	auto device = make_device();
	{
		const luxel::MeshData cube = luxel::make_cube();
		luxel::Mesh mesh(*device, cube);
		CHECK(mesh.vertex_count() == 24);
		CHECK(mesh.index_count() == 36);
		CHECK(mesh.vertices().bindless_index() != 0);
		CHECK(mesh.vertices().size() == 24 * sizeof(luxel::Vertex3D));
		CHECK(mesh.indices().bindless_index() == 0);
		CHECK(mesh.indices().size() == 36 * sizeof(uint32_t));
		CHECK(luxel::has_flag(mesh.indices().usage(), luxel::BufferUsage::Index));

		luxel::Mesh moved = std::move(mesh);
		CHECK(moved.index_count() == 36);
		CHECK(moved.vertices().ref_count() == 1);

		auto throws = [&](std::span<const luxel::Vertex3D> v, std::span<const uint32_t> i) {
			try { luxel::Mesh m(*device, v, i); }
			catch (const std::invalid_argument&) { return true; }
			return false;
		};
		const std::vector<uint32_t> two{ 0, 1 };
		const std::vector<uint32_t> out_of_range{ 0, 1, 24 };
		CHECK(throws({}, cube.indices));
		CHECK(throws(cube.vertices, {}));
		CHECK(throws(cube.vertices, two));            // no es múltiplo de 3
		CHECK(throws(cube.vertices, out_of_range));   // 24 no existe
	}
	CHECK(device->ref_count() == 1);
}

// 37. Renderer3D (R5f-2): un draw por objeto; más objetos de los que caben en
//     una reserva (k_max_objects_per_allocation) se suben en varios trozos;
//     logic_error si se usa fuera de orden; sin avisos de validación.
static void test_renderer3d(vitreum::Window& window)
{
	std::cout << "[37] Renderer3D: objetos, trozos y orden de uso\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();
	auto depth = rig.device->create_texture({
		.width = extent.width, .height = extent.height,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	});
	luxel::Renderer3D r3d(*rig.device, rig.swapchain->color_format(), luxel::Format::D32_Float);
	luxel::Mesh cube(*rig.device, luxel::make_cube());
	luxel::Mesh sphere(*rig.device, luxel::make_sphere(0.5f, 8, 16));

	auto expect_logic_error = [](auto&& f) {
		try { f(); } catch (const std::logic_error&) { return true; }
		return false;
	};

	const uint32_t many = luxel::Renderer3D::k_max_objects_per_allocation + 10;
	CHECK(luxel::Renderer3D::k_max_objects_per_allocation == luxel::k_frame_allocation_max_size / 160);   // 160 desde G2

	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame == nullptr) { return; }
	auto& cmd = frame->commands();
	cmd.begin_rendering({ .clear = {}, .depth = depth.get() });

	CHECK(expect_logic_error([&] { r3d.submit(cube, luxel::math::Matrix4x4{}); }));
	CHECK(expect_logic_error([&] { r3d.end(); }));

	// Lote vacío: ni pipeline ni draws.
	r3d.begin(*frame, luxel::math::Matrix4x4{}, {});
	CHECK(expect_logic_error([&] { r3d.begin(*frame, luxel::math::Matrix4x4{}, {}); }));
	r3d.end();
	CHECK(r3d.last_object_count() == 0 && r3d.last_draw_count() == 0);

	const luxel::MaterialHandle color = r3d.create_material({ .base_color = { 0.5f, 0.6f, 0.7f, 1.0f } });
	// Muchos objetos, mallas alternas y un color cualquiera: dos trozos.
	r3d.begin(*frame, luxel::math::Matrix4x4{}, {});
	for (uint32_t i = 0; i < many; ++i) {
		const auto model = luxel::math::Matrix4x4::translate({ 0.001f * static_cast<float>(i), 0.0f, 0.5f })
		                 * luxel::math::Matrix4x4::scale({ 0.01f, 0.01f, 0.01f });
		r3d.submit(i % 2 == 0 ? cube : sphere, model, color);
	}
	r3d.end();
	CHECK(r3d.last_object_count() == many);
	CHECK(r3d.last_draw_count() == many);
	CHECK(r3d.last_pipeline_bind_count() == 1);   // todo Lit

	cmd.end_rendering();
	rig.end(*frame);
	CHECK(rig.run_frame());
}

// 38. Renderer3D con materiales (R5f-3): el material por defecto existe,
//     create_material rechaza una textura sin Sampled (sin tocar la tabla),
//     submit rechaza un handle que no es del renderer, y una escena con Lit y
//     Unlit mezclados (y mallas alternas) se dibuja con UN cambio de pipeline
//     por tipo gracias al orden de end(); sin avisos de validación.
static void test_renderer3d_materials(vitreum::Window& window)
{
	std::cout << "[38] Renderer3D: materiales Lit/Unlit, textura sRGB y orden por pipeline\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();
	auto depth = rig.device->create_texture({
		.width = extent.width, .height = extent.height,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	});
	luxel::Renderer3D r3d(*rig.device, rig.swapchain->color_format(), luxel::Format::D32_Float);
	luxel::Mesh cube(*rig.device, luxel::make_cube());
	luxel::Mesh sphere(*rig.device, luxel::make_sphere(0.5f, 8, 16));

	auto expect_invalid_argument = [](auto&& f) {
		try { f(); } catch (const std::invalid_argument&) { return true; }
		return false;
	};

	CHECK(r3d.material_count() == 1);   // el de MaterialHandle{}
	CHECK(luxel::Renderer3D::k_max_materials == luxel::k_frame_allocation_max_size / 48);   // 48 desde G2

	// Una textura de profundidad no se puede muestrear: rechazada, y la tabla
	// no cambia.
	CHECK(expect_invalid_argument([&] { r3d.create_material({ .base_texture = depth.get() }); }));
	CHECK(r3d.material_count() == 1);

	// Una textura sRGB de 2x2 (tablero) con un sampler Nearest.
	const std::array<std::byte, 16> pixels{
		std::byte{ 255 }, std::byte{ 255 }, std::byte{ 255 }, std::byte{ 255 },
		std::byte{  40 }, std::byte{  40 }, std::byte{  40 }, std::byte{ 255 },
		std::byte{  40 }, std::byte{  40 }, std::byte{  40 }, std::byte{ 255 },
		std::byte{ 255 }, std::byte{ 255 }, std::byte{ 255 }, std::byte{ 255 },
	};
	auto checker = rig.device->create_texture({
		.width = 2, .height = 2,
		.format = luxel::Format::R8G8B8A8_SRGB,
		.usage = luxel::TextureUsage::Sampled,
		.mip_levels = 1,
		.initial_data = pixels
	});
	auto nearest = rig.device->create_sampler({
		.mag_filter = luxel::SamplerFilter::Nearest,
		.min_filter = luxel::SamplerFilter::Nearest
	});
	const luxel::MaterialHandle lit = r3d.create_material({
		.base_color = { 0.9f, 0.3f, 0.2f, 1.0f },
		.base_texture = checker.get(),
		.sampler = nearest.get(),
		.uv_scale = { 4.0f, 4.0f }
	});
	const luxel::MaterialHandle unlit = r3d.create_material({
		.type = luxel::MaterialType::Unlit,
		.base_color = { 1.0f, 0.9f, 0.4f, 1.0f }
	});
	CHECK(lit.index == 1 && unlit.index == 2);
	CHECK(r3d.material_count() == 3);

	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame == nullptr) { return; }
	auto& cmd = frame->commands();
	cmd.begin_rendering({ .clear = {}, .depth = depth.get() });

	r3d.begin(*frame, luxel::math::Matrix4x4{}, {});
	CHECK(expect_invalid_argument([&] { r3d.submit(cube, luxel::math::Matrix4x4{}, luxel::MaterialHandle{ 99 }); }));

	// Lit, Unlit, Lit, Unlit... con mallas alternas cada dos: en el orden de
	// envío serían 100 cambios de pipeline; ordenados, 2.
	constexpr uint32_t count = 100;
	for (uint32_t i = 0; i < count; ++i) {
		const auto model = luxel::math::Matrix4x4::translate({ -0.9f + 0.018f * static_cast<float>(i), 0.0f, 0.5f })
		                 * luxel::math::Matrix4x4::scale({ 0.015f, 0.015f, 0.015f });
		r3d.submit((i / 2) % 2 == 0 ? cube : sphere, model, i % 2 == 0 ? lit : unlit);
	}
	r3d.end();
	CHECK(r3d.last_object_count() == count);
	CHECK(r3d.last_draw_count() == count);
	CHECK(r3d.last_pipeline_bind_count() == 2);

	cmd.end_rendering();
	rig.end(*frame);
	CHECK(rig.run_frame());

	// La textura y el sampler pueden soltarse: el material guarda sus Ref.
	checker = {};
	nearest = {};
	CHECK(rig.run_frame());
}

// 39. Mipmaps, parte sin GPU (hito 9a): max_mip_levels y las reglas de
//     validate_texture_descriptor con mip_levels; un sampler con mip_filter
//     Nearest y Linear se crea sin avisos.
static void test_mip_levels()
{
	std::cout << "[39] mipmaps: max_mip_levels y validación\n";

	// Cadena completa: hasta que los DOS lados valen 1 (manda el largo).
	CHECK(luxel::max_mip_levels(1, 1) == 1);
	CHECK(luxel::max_mip_levels(2, 2) == 2);
	CHECK(luxel::max_mip_levels(3, 3) == 2);          // 3x3, 1x1
	CHECK(luxel::max_mip_levels(4, 4) == 3);
	CHECK(luxel::max_mip_levels(64, 64) == 7);
	CHECK(luxel::max_mip_levels(8, 2) == 4);          // 8x2, 4x1, 2x1, 1x1
	CHECK(luxel::max_mip_levels(300, 7) == 9);        // 300, 150, 75, 37, 18, 9, 4, 2, 1
	CHECK(luxel::max_mip_levels(7, 300) == 9);        // igual girada
	CHECK(luxel::max_mip_levels(1, 256) == 9);
	CHECK(luxel::max_mip_levels(255, 1) == 8);        // justo antes de una potencia de 2
	CHECK(luxel::max_mip_levels(4096, 4096) == 13);
	CHECK(luxel::max_mip_levels(UINT32_MAX, 1) == 32);
	CHECK(luxel::max_mip_levels(0, 5) == 0);          // sin textura, sin niveles
	CHECK(luxel::max_mip_levels(5, 0) == 0);

	// Reglas de la API (sin GPU).
	const auto data = make_texture_data(4, 4);
	const luxel::TextureDescriptor color{
		.width = 4, .height = 4,
		.format = luxel::Format::R8G8B8A8_UNorm,
		.usage = luxel::TextureUsage::Sampled,
		.initial_data = data
	};
	const luxel::TextureDescriptor depth{
		.width = 4, .height = 4,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	};
	auto valid = [](luxel::TextureDescriptor desc) {
		try { luxel::validate_texture_descriptor(desc); } catch (const std::exception&) { return false; }
		return true;
	};
	auto c = color;
	c.mip_levels = 3;                        CHECK(valid(c));    // 4x4, 2x2, 1x1
	c.mip_levels = 2;                        CHECK(valid(c));    // la cadena no tiene que ser completa
	c.mip_levels = luxel::k_full_mip_chain;  CHECK(valid(c));
	c.mip_levels = 4;                        CHECK(!valid(c));   // no hay nivel 3 en una de 4x4
	auto d = depth;
	CHECK(valid(d));
	d.mip_levels = 2;                        CHECK(!valid(d));
	d.mip_levels = luxel::k_full_mip_chain;  CHECK(!valid(d));   // profundidad: siempre 1

	// Los samplers con cualquier mip_filter (y maxLod sin límite).
	auto device = make_device();
	auto nearest = device->create_sampler({ .mip_filter = luxel::SamplerFilter::Nearest });
	auto linear = device->create_sampler({ .mip_filter = luxel::SamplerFilter::Linear });
	CHECK(nearest->bindless_index() != 0 && linear->bindless_index() != 0);
	CHECK(nearest->sampler_desc().mip_filter == luxel::SamplerFilter::Nearest);
}

// 40. Mipmaps en la GPU (hito 9b): texturas con varios niveles (cuadrada,
//     no cuadrada, sRGB, cadena parcial) se crean con el número real de
//     niveles y se dibujan PEQUEÑAS (el sampler baja a los niveles altos)
//     sin avisos de validación: si algún nivel no acaba en ShaderReadOnly, la
//     validación protesta al dibujar.
static void test_mip_generation(vitreum::Window& window)
{
	std::cout << "[40] mipmaps: generación con blits y dibujo\n";

	CHECK(luxel::vulkan::mip_extent(300, 0) == 300);
	CHECK(luxel::vulkan::mip_extent(300, 3) == 37);
	CHECK(luxel::vulkan::mip_extent(7, 3) == 1);
	CHECK(luxel::vulkan::mip_extent(1, 40) == 1);

	FrameRig rig(window);
	struct Case { uint32_t w, h, mips, expected; luxel::Format format; };
	const Case cases[] = {
		{ 64, 64, luxel::k_full_mip_chain, 7, luxel::Format::R8G8B8A8_UNorm },
		{ 300, 7, luxel::k_full_mip_chain, 9, luxel::Format::R8G8B8A8_UNorm },
		{ 7, 300, luxel::k_full_mip_chain, 9, luxel::Format::R8G8B8A8_SRGB },
		{ 64, 64, 3, 3, luxel::Format::R8G8B8A8_SRGB },              // cadena parcial
		{ 2, 2, luxel::k_full_mip_chain, 2, luxel::Format::B8G8R8A8_UNorm },
	};
	std::vector<luxel::Ref<luxel::Texture>> textures;
	for (const Case& c : cases) {
		const auto data = make_texture_data(c.w, c.h);
		auto texture = rig.device->create_texture({
			.width = c.w, .height = c.h,
			.format = c.format,
			.usage = luxel::TextureUsage::Sampled,
			.mip_levels = c.mips,
			.initial_data = data
		});
		CHECK(texture->mip_levels() == c.expected);
		CHECK(texture->bindless_index() != 0);
		textures.push_back(texture);
	}

	// Dibujarlas de varios tamaños, del normal a casi nada: el sampler recorre
	// todos los niveles.
	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());
	for (int frame_number = 0; frame_number < 3; ++frame_number)
	{
		auto* frame = rig.begin();
		if (frame == nullptr) { continue; }
		frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
		r2d.begin(*frame, luxel::math::Matrix4x4::Identity());
		float x = -0.9f;
		for (const auto& texture : textures) {
			for (float size = 0.4f; size > 0.001f; size *= 0.5f) {
				r2d.draw_quad({ .position = { x, 0.0f }, .size = { size, size }, .texture = texture.get() });
			}
			x += 0.4f;
		}
		r2d.end();
		frame->commands().end_rendering();
		rig.end(*frame);
	}
	CHECK(rig.run_frame());
}

// 41. Anisotropía (hito 9c): max_anisotropy < 1 o NaN se rechaza; 1 (apagada),
//     16 y uno exagerado (se recorta al límite de la GPU) se crean y se usan
//     para dibujar una textura con mipmaps sin avisos de validación.
static void test_sampler_anisotropy(vitreum::Window& window)
{
	std::cout << "[41] samplers con anisotropía\n";
	FrameRig rig(window);

	auto throws = [&](float anisotropy) {
		try { rig.device->create_sampler({ .max_anisotropy = anisotropy }); }
		catch (const std::invalid_argument&) { return true; }
		return false;
	};
	CHECK(throws(0.0f));
	CHECK(throws(0.5f));
	CHECK(throws(-4.0f));
	CHECK(throws(std::numeric_limits<float>::quiet_NaN()));
	CHECK(!throws(1.0f));

	auto aniso = rig.device->create_sampler({ .max_anisotropy = 16.0f });
	auto huge = rig.device->create_sampler({ .max_anisotropy = 1000.0f });   // se recorta, no falla
	CHECK(aniso->sampler_desc().max_anisotropy == 16.0f);

	const auto data = make_texture_data(64, 64);
	auto texture = rig.device->create_texture({
		.width = 64, .height = 64,
		.format = luxel::Format::R8G8B8A8_SRGB,
		.usage = luxel::TextureUsage::Sampled,
		.mip_levels = luxel::k_full_mip_chain,
		.initial_data = data
	});

	luxel::Renderer2D r2d(*rig.device, rig.swapchain->color_format());
	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame == nullptr) { return; }
	frame->commands().begin_rendering({ .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
	r2d.begin(*frame, luxel::math::Matrix4x4::Identity());
	// Quads muy estrechos: la textura se ve "aplastada" en un eje.
	r2d.draw_quad({ .position = { -0.5f, 0.0f }, .size = { 1.0f, 0.02f }, .texture = texture.get(), .sampler = aniso.get() });
	r2d.draw_quad({ .position = {  0.5f, 0.0f }, .size = { 1.0f, 0.02f }, .texture = texture.get(), .sampler = huge.get() });
	r2d.end();
	frame->commands().end_rendering();
	rig.end(*frame);
	CHECK(rig.run_frame());
}

// 42. Renderer3D, G2: recorte por alfa (alpha_cutoff del material) y un trozo
//     de textura por envío (UvRect). Validación (fuera de [0, 1], NaN, UvRect
//     no finito) y un lote con sprites recortados, celdas de una hoja y una
//     volteada (min.x > max.x), sin avisos de validación. El resultado en
//     pantalla se comprueba a ojo en games/iria25d (no hay lectura de píxeles).
static void test_renderer3d_sprites(vitreum::Window& window)
{
	std::cout << "[42] Renderer3D: alpha_cutoff y UvRect (G2)\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();
	auto depth = rig.device->create_texture({
		.width = extent.width, .height = extent.height,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	});
	luxel::Renderer3D r3d(*rig.device, rig.swapchain->color_format(), luxel::Format::D32_Float);
	luxel::Mesh cube(*rig.device, luxel::make_cube());

	auto expect_invalid_argument = [](auto&& f) {
		try { f(); } catch (const std::invalid_argument&) { return true; }
		return false;
	};

	// alpha_cutoff: de 0 a 1, ambos incluidos; fuera o NaN, rechazado sin
	// tocar la tabla.
	const uint32_t before = r3d.material_count();
	CHECK(expect_invalid_argument([&] { r3d.create_material({ .alpha_cutoff = -0.1f }); }));
	CHECK(expect_invalid_argument([&] { r3d.create_material({ .alpha_cutoff = 1.1f }); }));
	CHECK(expect_invalid_argument([&] { r3d.create_material({ .alpha_cutoff = std::numeric_limits<float>::quiet_NaN() }); }));
	CHECK(r3d.material_count() == before);
	CHECK(!expect_invalid_argument([&] { (void)r3d.create_material({ .alpha_cutoff = 0.0f }); }));
	CHECK(!expect_invalid_argument([&] { (void)r3d.create_material({ .alpha_cutoff = 1.0f }); }));

	// Una "hoja" de 2x2 celdas RGBA sRGB: dos opacas y dos transparentes.
	const std::array<std::byte, 16> pixels{
		std::byte{ 255 }, std::byte{  80 }, std::byte{  80 }, std::byte{ 255 },
		std::byte{   0 }, std::byte{   0 }, std::byte{   0 }, std::byte{   0 },
		std::byte{   0 }, std::byte{   0 }, std::byte{   0 }, std::byte{   0 },
		std::byte{  80 }, std::byte{  80 }, std::byte{ 255 }, std::byte{ 255 },
	};
	auto sheet = rig.device->create_texture({
		.width = 2, .height = 2,
		.format = luxel::Format::R8G8B8A8_SRGB,
		.usage = luxel::TextureUsage::Sampled,
		.mip_levels = 1,
		.initial_data = pixels
	});
	auto nearest_clamp = rig.device->create_sampler({
		.mag_filter = luxel::SamplerFilter::Nearest,
		.min_filter = luxel::SamplerFilter::Nearest,
		.address_mode_u = luxel::SamplerAddressMode::ClampToEdge,
		.address_mode_v = luxel::SamplerAddressMode::ClampToEdge
	});
	const luxel::MaterialHandle sprite = r3d.create_material({
		.type = luxel::MaterialType::Unlit,
		.base_texture = sheet.get(),
		.sampler = nearest_clamp.get(),
		.alpha_cutoff = 0.5f
	});
	const luxel::MaterialHandle lit_cut = r3d.create_material({
		.base_texture = sheet.get(),
		.sampler = nearest_clamp.get(),
		.alpha_cutoff = 0.5f
	});

	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame == nullptr) { return; }
	auto& cmd = frame->commands();
	cmd.begin_rendering({ .clear = {}, .depth = depth.get() });
	r3d.begin(*frame, luxel::math::Matrix4x4{}, {});

	constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	constexpr float inf = std::numeric_limits<float>::infinity();
	CHECK(expect_invalid_argument([&] { r3d.submit(cube, luxel::math::Matrix4x4{}, sprite, { { nan, 0.0f }, { 1.0f, 1.0f } }); }));
	CHECK(expect_invalid_argument([&] { r3d.submit(cube, luxel::math::Matrix4x4{}, sprite, { { 0.0f, 0.0f }, { 1.0f, inf } }); }));

	// (No se llama "small": <windows.h> lo define como macro.)
	const auto tile_at = [](float x) {
		return luxel::math::Matrix4x4::translate({ x, 0.0f, 0.5f }) * luxel::math::Matrix4x4::scale({ 0.2f, 0.2f, 0.2f });
	};
	r3d.submit(cube, tile_at(-0.6f), sprite);                                         // la hoja entera
	r3d.submit(cube, tile_at(-0.2f), sprite, { { 0.0f, 0.0f }, { 0.5f, 0.5f } });    // celda de arriba a la izquierda
	r3d.submit(cube, tile_at( 0.2f), sprite, { { 1.0f, 0.5f }, { 0.5f, 1.0f } });    // abajo a la derecha, volteada
	r3d.submit(cube, tile_at( 0.6f), lit_cut, { { 0.5f, 0.0f }, { 1.0f, 0.5f } });   // transparente: todo descartado
	r3d.end();
	CHECK(r3d.last_object_count() == 4);
	CHECK(r3d.last_draw_count() == 4);

	cmd.end_rendering();
	rig.end(*frame);
	CHECK(rig.run_frame());
}

// 43. Renderer3D, G3b: niebla. begin con Camera3D valida la Fog antes de
//     abrir el lote (si lanza, el siguiente begin funciona); apagada por
//     defecto; y un lote con niebla (con objetos cerca y lejos) y otro con el
//     begin antiguo (sin cámara, sin niebla) en el mismo frame, sin avisos de
//     validación. El aspecto se comprueba a ojo en games/iria25d.
static void test_renderer3d_fog(vitreum::Window& window)
{
	std::cout << "[43] Renderer3D: niebla (G3b)\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();
	auto depth = rig.device->create_texture({
		.width = extent.width, .height = extent.height,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	});
	luxel::Renderer3D r3d(*rig.device, rig.swapchain->color_format(), luxel::Format::D32_Float);
	luxel::Mesh cube(*rig.device, luxel::make_cube());
	const luxel::MaterialHandle unlit = r3d.create_material({ .type = luxel::MaterialType::Unlit });

	luxel::Camera3D camera(60.0f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.1f, 100.0f);
	camera.set_position({ 0.0f, 0.0f, 5.0f });

	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame == nullptr) { return; }
	auto& cmd = frame->commands();
	cmd.begin_rendering({ .clear = {}, .depth = depth.get() });

	auto rejects = [&](const luxel::Fog& fog) {
		try { r3d.begin(*frame, camera, {}, fog); }
		catch (const std::invalid_argument&) { return true; }
		r3d.end();   // no debería llegar aquí: cerrar el lote para no estropear lo siguiente
		return false;
	};
	constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	constexpr float inf = std::numeric_limits<float>::infinity();
	CHECK(rejects({ .start = -1.0f, .end = 10.0f }));   // start negativo
	CHECK(rejects({ .start = 10.0f, .end = 5.0f }));    // end < start
	CHECK(rejects({ .start = 5.0f, .end = 5.0f }));     // rango vacío (y no es el "apagada" 0-0)
	CHECK(rejects({ .start = nan, .end = 10.0f }));
	CHECK(rejects({ .start = 0.0f, .end = inf }));
	CHECK(rejects({ .color = { nan, 0.0f, 0.0f }, .start = 1.0f, .end = 10.0f }));

	// Tras los rechazos no quedó ningún lote abierto: begin funciona. Con
	// niebla: un cubo cerca (sin niebla) y otros cada vez más lejos.
	r3d.begin(*frame, camera, {}, { .color = { 0.7f, 0.8f, 0.9f }, .start = 3.0f, .end = 30.0f });
	for (int i = 0; i < 8; ++i) {
		r3d.submit(cube, luxel::math::Matrix4x4::translate({ -2.0f + 0.6f * static_cast<float>(i), 0.0f, -5.0f * static_cast<float>(i) }),
		           unlit);
	}
	r3d.end();
	CHECK(r3d.last_draw_count() == 8);

	// Apagada por defecto, y el begin antiguo (sin cámara) en el mismo frame.
	r3d.begin(*frame, camera, {});
	r3d.submit(cube, luxel::math::Matrix4x4::translate({ 0.0f, 1.5f, -3.0f }));
	r3d.end();
	r3d.begin(*frame, camera.view_proj_matrix(), {});
	r3d.submit(cube, luxel::math::Matrix4x4::translate({ 0.0f, -1.5f, -3.0f }));
	r3d.end();
	CHECK(r3d.last_draw_count() == 1);

	cmd.end_rendering();
	rig.end(*frame);
	CHECK(rig.run_frame());
}

// 44. Renderer3D: materiales de dos caras (M5b). Los cuatro pipelines (Lit y
//     Unlit, con y sin culling) mezclados en un lote se enlazan una vez cada
//     uno; un quad visto POR DETRÁS (con two_sided se dibuja, con Back no) y
//     el SV_IsFrontFace del PS Lit, sin avisos de validación.
static void test_renderer3d_two_sided(vitreum::Window& window)
{
	std::cout << "[44] Renderer3D: materiales de dos caras (M5b)\n";
	FrameRig rig(window);
	const auto extent = rig.swapchain->extent();
	auto depth = rig.device->create_texture({
		.width = extent.width, .height = extent.height,
		.format = luxel::Format::D32_Float,
		.usage = luxel::TextureUsage::DepthAttachment
	});
	luxel::Renderer3D r3d(*rig.device, rig.swapchain->color_format(), luxel::Format::D32_Float);
	luxel::Mesh quad(*rig.device, luxel::make_quad(1.0f, 1.0f));

	const luxel::MaterialHandle lit = r3d.create_material({});
	const luxel::MaterialHandle lit_two = r3d.create_material({ .base_color = { 0.3f, 0.8f, 0.3f, 1.0f }, .two_sided = true });
	const luxel::MaterialHandle unlit = r3d.create_material({ .type = luxel::MaterialType::Unlit });
	const luxel::MaterialHandle unlit_two = r3d.create_material({ .type = luxel::MaterialType::Unlit, .two_sided = true });
	CHECK(r3d.material_count() == 5);

	// La cámara en +Z mirando a -Z; make_quad mira a +Z (hacia ella). Girado
	// media vuelta en Y, el quad enseña su cara de atrás.
	luxel::Camera3D camera(60.0f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.1f, 100.0f);
	camera.set_position({ 0.0f, 0.0f, 5.0f });
	const auto backwards = luxel::math::Matrix4x4::rotateY(3.14159265f);

	auto* frame = rig.begin();
	CHECK(frame != nullptr);
	if (frame == nullptr) { return; }
	auto& cmd = frame->commands();
	cmd.begin_rendering({ .clear = {}, .depth = depth.get() });

	// Los cuatro, alternos y con la luz al otro lado del quad girado (la cara
	// de atrás, con la normal volteada, mira a la cámara y a +Z; la luz viene de
	// -Z: esa cara queda en sombra, solo ambiente).
	const luxel::MaterialHandle materials[] = { lit, lit_two, unlit, unlit_two };
	r3d.begin(*frame, camera, { .direction = { 0.0f, 0.0f, -1.0f } });
	for (int i = 0; i < 16; ++i) {
		const float x = -3.0f + 0.4f * static_cast<float>(i);
		r3d.submit(quad, luxel::math::Matrix4x4::translate({ x, 0.0f, 0.0f }) * backwards, materials[i % 4]);
	}
	r3d.end();
	CHECK(r3d.last_object_count() == 16);
	CHECK(r3d.last_draw_count() == 16);
	CHECK(r3d.last_pipeline_bind_count() == 4);

	// Solo materiales de un tipo y de dos caras: un pipeline.
	r3d.begin(*frame, camera, {});
	r3d.submit(quad, backwards, lit_two);
	r3d.submit(quad, luxel::math::Matrix4x4::translate({ 0.0f, 1.2f, 0.0f }), lit_two);   // y por delante
	r3d.end();
	CHECK(r3d.last_pipeline_bind_count() == 1);

	cmd.end_rendering();
	rig.end(*frame);
	CHECK(rig.run_frame());
}
