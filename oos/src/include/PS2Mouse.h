#ifndef PS2MOUSE_H
#define PS2MOUSE_H

class PS2Mouse
{
public:
	// Called during boot with interrupts disabled.
	static void Initialize();
	static void InterruptEntrance();

private:
	static void HandleInterrupt();
};

#endif
