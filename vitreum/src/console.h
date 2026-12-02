#pragma once

namespace vitreum
{
	// Hace que la consola del proceso interprete en UTF-8 lo que se escribe
	// con std::cout, para que las tildes, la ñ y los emojis salgan bien.
	//
	// Por qué hace falta en Windows: el código fuente y nuestras cadenas están
	// en UTF-8, pero la consola, por defecto, lee los bytes con la página de
	// códigos de la región (850 o 1252 en España): "vértices" sale como
	// "vÃ©rtices". En otros sistemas la consola ya es UTF-8 y no hace nada.
	//
	// Afecta a la consola entera, no a una ventana: por eso es una función
	// libre y no un método de Window. Llamarla al principio de main, antes de
	// escribir nada.
	void enable_utf8_console();
}
