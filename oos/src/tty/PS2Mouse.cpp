#include "PS2Mouse.h"
#include "Chip8259A.h"
#include "CRT.h"
#include "IOPort.h"
#include "Regs.h"

namespace
{
	const unsigned short DATA_PORT = 0x60;
	const unsigned short STATUS_PORT = 0x64;
	const unsigned char OUTPUT_FULL = 0x01;
	const unsigned char INPUT_FULL = 0x02;
	const unsigned char AUX_DATA = 0x20;
	const unsigned char DATA_ERROR = 0xC0;
	const unsigned int POLL_LIMIT = 100000;

	const unsigned char READ_CONFIG = 0x20;
	const unsigned char WRITE_CONFIG = 0x60;
	const unsigned char DISABLE_AUX = 0xA7;
	const unsigned char ENABLE_AUX = 0xA8;
	const unsigned char DISABLE_KEYBOARD = 0xAD;
	const unsigned char ENABLE_KEYBOARD = 0xAE;
	const unsigned char SEND_TO_AUX = 0xD4;
	const unsigned char AUX_IRQ = 0x02;
	const unsigned char AUX_CLOCK_OFF = 0x20;

	const unsigned char SET_SAMPLE_RATE = 0xF3;
	const unsigned char GET_ID = 0xF2;
	const unsigned char STOP_REPORTING = 0xF5;
	const unsigned char START_REPORTING = 0xF4;
	const unsigned char ACK = 0xFA;
	const unsigned char RESEND = 0xFE;
	const unsigned char STANDARD_MOUSE = 0;
	const unsigned char WHEEL_MOUSE = 3;
	const unsigned char EXPLORER_MOUSE = 4;

	unsigned char mouseType;
	unsigned char packet[4];
	unsigned int packetLength;
	unsigned int packetSize;

	bool WritePort(unsigned short port, unsigned char value)
	{
		for (unsigned int i = 0; i < POLL_LIMIT; ++i)
		{
			if ((IOPort::InByte(STATUS_PORT) & INPUT_FULL) == 0)
			{
				IOPort::OutByte(port, value);
				return true;
			}
		}
		return false;
	}

	bool ReadOutput(bool auxiliary, unsigned char& value)
	{
		for (unsigned int i = 0; i < POLL_LIMIT; ++i)
		{
			unsigned char status = IOPort::InByte(STATUS_PORT);
			if ((status & OUTPUT_FULL) == 0)
				continue;
			if (((status & AUX_DATA) != 0) != auxiliary)
				return false;
			value = IOPort::InByte(DATA_PORT);
			return (status & DATA_ERROR) == 0;
		}
		return false;
	}

	bool DrainOutput()
	{
		// The keyboard clock is stopped. Discard bytes left over from BIOS.
		for (unsigned int i = 0; i < POLL_LIMIT; ++i)
		{
			unsigned char status = IOPort::InByte(STATUS_PORT);
			if (status & OUTPUT_FULL)
				IOPort::InByte(DATA_PORT);
			else if ((status & INPUT_FULL) == 0)
				return true;
		}
		return false;
	}

	bool WriteConfig(unsigned char value)
	{
		return WritePort(STATUS_PORT, WRITE_CONFIG) && WritePort(DATA_PORT, value);
	}

	bool Send(unsigned char value)
	{
		for (unsigned int attempt = 0; attempt < 3; ++attempt)
		{
			unsigned char response;
			if (!WritePort(STATUS_PORT, SEND_TO_AUX) ||
					!WritePort(DATA_PORT, value) || !ReadOutput(true, response))
				return false;
			if (response == ACK)
				return true;
			if (response != RESEND)
				return false;
		}
		return false;
	}

	bool SetSampleRate(unsigned char rate)
	{
		return Send(SET_SAMPLE_RATE) && Send(rate);
	}

	void DecodeByte(unsigned char value)
	{
		if (packetLength == 0 && (value & 0x08) == 0)
			return;
		packet[packetLength++] = value;
		if (packetLength < packetSize)
			return;
		packetLength = 0;

		int deltaX = (int)packet[1] - ((packet[0] & 0x10) ? 256 : 0);
		int deltaY = (int)packet[2] - ((packet[0] & 0x20) ? 256 : 0);
		if (packet[0] & 0x40)
			deltaX = 0;
		if (packet[0] & 0x80)
			deltaY = 0;

		int wheel = packetSize == 4 ? packet[3] : 0;
		if (mouseType == EXPLORER_MOUSE)
		{
			switch (wheel & 0xC0)
			{
			case 0x40:	// Horizontal wheel
				wheel = 0;
				break;
			case 0x80:	// Extended vertical wheel
				wheel = (wheel & 0x3F) - ((wheel & 0x20) ? 64 : 0);
				break;
			default:
				wheel = (wheel & 0x0F) - ((wheel & 0x08) ? 16 : 0);
				break;
			}
		}
		else if (wheel & 0x80)
		{
			wheel -= 256;
		}
		CRT::MouseInput(deltaX, deltaY, wheel, (packet[0] & 0x01) != 0);
	}
}

void PS2Mouse::Initialize()
{
	mouseType = 0;
	packetLength = 0;
	packetSize = 0;

	// Quiesce both ports while reading the controller's shared output buffer.
	if (!WritePort(STATUS_PORT, DISABLE_KEYBOARD))
		return;
	unsigned char config;
	bool gotConfig = WritePort(STATUS_PORT, DISABLE_AUX) &&
		DrainOutput() && WritePort(STATUS_PORT, READ_CONFIG) && ReadOutput(false, config);
	unsigned char id = 0;
	bool enabled = gotConfig && WriteConfig(config & ~(AUX_IRQ | AUX_CLOCK_OFF)) &&
		WritePort(STATUS_PORT, ENABLE_AUX) && Send(STOP_REPORTING) &&
		SetSampleRate(200) && SetSampleRate(100) && SetSampleRate(80) &&
		Send(GET_ID) && ReadOutput(true, id) &&
		(id == STANDARD_MOUSE || id == WHEEL_MOUSE || id == EXPLORER_MOUSE) &&
		Send(START_REPORTING) && WriteConfig((config | AUX_IRQ) & ~AUX_CLOCK_OFF);

	if (!enabled)
		WritePort(STATUS_PORT, DISABLE_AUX);
	if (!WritePort(STATUS_PORT, ENABLE_KEYBOARD))
	{
		WritePort(STATUS_PORT, DISABLE_AUX);
		return;
	}
	if (enabled)
	{
		mouseType = id;
		packetSize = id == STANDARD_MOUSE ? 3 : 4;
		Chip8259A::IrqEnable(Chip8259A::IRQ_MOUSE);
	}
}

void PS2Mouse::InterruptEntrance()
{
	SaveContext();
	SwitchToKernel();
	CallHandler(PS2Mouse, HandleInterrupt);
	RestoreContext();
	Leave();
	InterruptReturn();
}

void PS2Mouse::HandleInterrupt()
{
	unsigned char status = IOPort::InByte(STATUS_PORT);
	if ((status & (OUTPUT_FULL | AUX_DATA)) == (OUTPUT_FULL | AUX_DATA))
	{
		unsigned char value = IOPort::InByte(DATA_PORT);
		if (status & DATA_ERROR)
			packetLength = 0;
		else if (packetSize != 0)
			DecodeByte(value);
	}

	IOPort::OutByte(Chip8259A::SLAVE_IO_PORT_1, Chip8259A::EOI);
	IOPort::OutByte(Chip8259A::MASTER_IO_PORT_1, Chip8259A::EOI);
}
