#include <vitreum/vitreum.h>
#include <luxel/luxel.h>
#include "game.h"
#include "keyboard_state.h"
#include <algorithm>
#include <chrono>
#include <exception>
#include <iostream>
#include <stdexcept>

// Iria 2.5D (hito G): arranque y bucle principal. La plataforma (ventana,
// eventos, swapchain, tiempo) vive aquí; el juego, en Game.

namespace
{
	// vitreum y luxel no se conocen: la aplicación traduce el handle nativo.
	luxel::WindowHandle to_luxel(const vitreum::NativeWindowHandle& handle)
	{
		luxel::WindowHandle result{};
		if (handle.platform == vitreum::NativePlatform::Win32) {
			result.platform = luxel::PlatformType::Windows;
			result.windows.hinstance = handle.win32.hinstance;
			result.windows.hwnd = handle.win32.hwnd;
		}
		return result;
	}

	// Vacía la cola de eventos de la ventana: el teclado se queda con lo suyo y
	// un cambio de tamaño se le pasa a la swapchain (que se recrea al empezar
	// el siguiente frame). Cerrar ya deja should_close() a true.
	void process_events(vitreum::Window& window, luxel::Swapchain& swapchain, KeyboardState& keyboard)
	{
		while (window.has_pending_events())
		{
			const auto event = window.pop_event();
			if (!event) {
				continue;
			}
			keyboard.on_event(*event);
			if (event->type == vitreum::WinEventType::Resize) {
				swapchain.resize({ static_cast<uint32_t>(event->size.width), static_cast<uint32_t>(event->size.height) });
			}
		}
	}

	void run()
	{
		// Lo primero, antes de que nadie escriba en la consola (el device ya
		// escribe el nombre de la GPU): tildes y emojis bien en Windows.
		vitreum::enable_utf8_console();

		auto device =luxel::create_device({ .backend = luxel::Backend::Vulkan, .debug = true });

		// El orden de las variables importa: se destruyen al revés. El juego
		// (que usa la swapchain en render) muere antes que ella, y ella antes
		// que la ventana de cuyo HWND salió su surface.
		vitreum::Window window;
		if (!window.create({ "Iria 2.5D - A/D o flechas: correr, W/S: fondo, espacio: saltar", { 1280, 720 } })) {
			throw std::runtime_error("No se pudo crear la ventana");
		}

		auto swapchain = device->create_swapchain({
			.window = to_luxel(window.native_handle()),
			.size   = { static_cast<uint32_t>(window.width()), static_cast<uint32_t>(window.height()) },
			.vsync  = true
		});
		Game game(*device, swapchain->color_format());
		KeyboardState keyboard;

		window.show();
		window.request_focus();

		// Bucle principal (G1, escrito por el usuario). Cada vuelta: eventos;
		// salir en cuanto se pide el cierre (sin un frame de más); minimizada,
		// dormir hasta el siguiente mensaje; dt con tope de 50 ms (tras minimizar
		// o un breakpoint, un dt enorme haría saltar la física y la cámara);
		// update ANTES de dibujar; begin_frame puede devolver nullptr (no se
		// dibuja esa vuelta) y el tamaño se lee después de él (la swapchain pudo
		// recrearse); y keyboard.end_frame() SIEMPRE, se dibuje o no: si no, un
		// was_pressed de una vuelta sin frame se contaría dos veces.
		auto last_time = std::chrono::steady_clock::now();

		while (true)
		{
			window.poll_events();
			process_events(window, *swapchain, keyboard);

			if (window.should_close()) {
				break;
			}

			if (window.is_minimized()) {
				window.wait_events();
				continue;
			}

			const auto now = std::chrono::steady_clock::now();
			const float dt = std::min(std::chrono::duration<float>(now - last_time).count(), 0.05f);
			last_time = now;

			game.update(dt, keyboard);

			auto* frame = device->begin_frame(*swapchain);

			if (frame)
			{
				const auto extent = swapchain->extent();
				game.render(*frame, extent);
				device->end_frame(*frame);
			}

			keyboard.end_frame();
		}
	}
}

int main()
{
	try {
		run();
		return 0;
	}
	catch (const std::exception& e) {
		std::cerr << "Error: " << e.what() << "\n";
		return 1;
	}
}
