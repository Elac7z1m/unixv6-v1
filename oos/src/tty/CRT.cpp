#include "CRT.h"
#include "Assembly.h"
#include "IOPort.h"
#include "TTy.h"

namespace
{
	// The latest editable input bytes, each occupying one to eight cells.
	const unsigned int EDIT_CAPACITY = TTy_Queue::TTY_BUF_SIZE;
	unsigned char editWidths[EDIT_CAPACITY];

	int Clamp(int value, int maximum)
	{
		if (value < 0)
			return 0;
		return value > maximum ? maximum : value;
	}
}

volatile unsigned short* CRT::m_VideoMemory = (volatile unsigned short*)0xC00B8000;
unsigned short CRT::m_Lines[BUFFER_ROWS][TEXT_COLUMNS];
unsigned int CRT::m_FirstRow;
unsigned int CRT::m_RowCount;
unsigned int CRT::m_ViewTop;
unsigned int CRT::m_VisibleRows = DEFAULT_ROWS;
unsigned int CRT::m_CursorX;
unsigned int CRT::m_EditEnd;
unsigned int CRT::m_EditCount;
bool CRT::m_Ready;
int CRT::m_MouseX;
int CRT::m_MouseY;
bool CRT::m_MouseVisible;
bool CRT::m_LeftDown;
int CRT::m_DragOffset;

void CRT::CRTStart(TTy* tty, bool inputEcho)
{
	InterruptGuard guard;
	if (inputEcho)
	{
		m_ViewTop = LatestTop();
		m_DragOffset = -1;
	}
	else
	{
		m_EditCount = 0;
	}

	char ch;
	while ((ch = tty->t_outq.GetChar()) != TTy::GET_ERROR)
	{
		switch (ch)
		{
		case '\n':
			NextLine();
			m_EditCount = 0;
			break;
		case '\b':
			BackSpace();
			break;
		case '\t':
		{
			unsigned int width = 8 - m_CursorX % 8;
			if (width > TEXT_COLUMNS - m_CursorX)
				width = TEXT_COLUMNS - m_CursorX;
			WriteEditableChar(' ', width);
			break;
		}
		case 0x15:
			break;
		default:
			WriteEditableChar(ch, 1);
			break;
		}
	}

	if (!inputEcho)
		m_EditCount = 0;
	Render();
}

unsigned short* CRT::Row(unsigned int row)
{
	return m_Lines[(m_FirstRow + row) % BUFFER_ROWS];
}

void CRT::ClearRow(unsigned int row)
{
	unsigned short* cells = Row(row);
	for (unsigned int col = 0; col < TEXT_COLUMNS; ++col)
		cells[col] = BLANK;
}

void CRT::ClearScreen()
{
	InterruptGuard guard;
	m_FirstRow = 0;
	m_RowCount = 1;
	m_ViewTop = 0;
	m_CursorX = 0;
	m_EditEnd = 0;
	m_EditCount = 0;
	m_MouseX = COLUMNS * CELL_WIDTH / 2;
	m_MouseY = m_VisibleRows * CELL_HEIGHT / 2;
	m_MouseVisible = false;
	m_LeftDown = false;
	m_DragOffset = -1;
	ClearRow(0);
	m_Ready = true;
	Render();
}

void CRT::DiscardOldRows()
{
	unsigned int maximum = HISTORY_ROWS + m_VisibleRows;
	if (m_RowCount > maximum)
	{
		unsigned int discarded = m_RowCount - maximum;
		m_FirstRow = (m_FirstRow + discarded) % BUFFER_ROWS;
		m_RowCount = maximum;
		m_ViewTop = m_ViewTop >= discarded ? m_ViewTop - discarded : 0;
	}
}

void CRT::Resize(unsigned int rows)
{
	InterruptGuard guard;
	const bool following = m_ViewTop == LatestTop();
	m_VisibleRows = rows;
	DiscardOldRows();
	if (following || m_ViewTop > LatestTop())
		m_ViewTop = LatestTop();

	m_MouseY = Clamp(m_MouseY, m_VisibleRows * CELL_HEIGHT - 1);
	m_DragOffset = -1;
	Render();
}

void CRT::NextLine()
{
	const bool following = m_ViewTop == LatestTop();
	m_CursorX = 0;
	++m_RowCount;
	DiscardOldRows();
	ClearRow(m_RowCount - 1);
	if (following)
		m_ViewTop = LatestTop();
}

void CRT::WriteChar(char ch)
{
	Row(m_RowCount - 1)[m_CursorX] = (unsigned char)ch | COLOR;
	if (++m_CursorX == TEXT_COLUMNS)
		NextLine();
}

void CRT::WriteEditableChar(char ch, unsigned int width)
{
	editWidths[m_EditEnd] = width;
	m_EditEnd = (m_EditEnd + 1) % EDIT_CAPACITY;
	if (m_EditCount < EDIT_CAPACITY)
		++m_EditCount;
	for (unsigned int i = 0; i < width; ++i)
		WriteChar(ch);
}

void CRT::BackSpace()
{
	if (m_EditCount == 0)
		return;

	--m_EditCount;
	m_EditEnd = (m_EditEnd + EDIT_CAPACITY - 1) % EDIT_CAPACITY;
	unsigned int width = editWidths[m_EditEnd];
	while (width-- > 0)
	{
		if (m_CursorX == 0)
		{
			if (m_RowCount == 1)
				break;
			// An erased soft wrap can release the blank row at the end.
			--m_RowCount;
			m_CursorX = TEXT_COLUMNS;
		}
		Row(m_RowCount - 1)[--m_CursorX] = BLANK;
	}
	if (m_ViewTop > LatestTop())
		m_ViewTop = LatestTop();
}

unsigned int CRT::LatestTop()
{
	return m_RowCount > m_VisibleRows ? m_RowCount - m_VisibleRows : 0;
}

int CRT::ThumbHeight()
{
	if (m_RowCount <= m_VisibleRows)
		return m_VisibleRows;
	int height = m_VisibleRows * m_VisibleRows / m_RowCount;
	return height > 0 ? height : 1;
}

int CRT::ThumbTop()
{
	unsigned int range = LatestTop();
	return range ? (m_ViewTop * (m_VisibleRows - ThumbHeight()) + range / 2) / range : 0;
}

int CRT::MouseCell()
{
	return m_MouseVisible ? (m_MouseY / CELL_HEIGHT) * COLUMNS + m_MouseX / CELL_WIDTH : -1;
}

void CRT::MouseInput(int deltaX, int deltaY, int wheel, bool leftDown)
{
	if (!m_Ready)
		return;

	unsigned int oldView = m_ViewTop;
	int oldCell = MouseCell();
	int oldMouseRow = m_MouseY / CELL_HEIGHT;
	m_MouseX = Clamp(m_MouseX + deltaX, COLUMNS * CELL_WIDTH - 1);
	m_MouseY = Clamp(m_MouseY - deltaY, m_VisibleRows * CELL_HEIGHT - 1);
	m_MouseVisible = m_MouseVisible || deltaX || deltaY || leftDown;
	int mouseRow = m_MouseY / CELL_HEIGHT;

	int range = LatestTop();
	if (wheel != 0)
	{
		m_ViewTop = Clamp((int)m_ViewTop + wheel * 3, range);
		m_DragOffset = -1;
	}
	else if (!leftDown)
	{
		m_DragOffset = -1;
	}
	else if (range > 0)
	{
		int height = ThumbHeight();
		if (!m_LeftDown && m_MouseX / CELL_WIDTH == COLUMNS - 1)
		{
			int top = ThumbTop();
			if (mouseRow >= top && mouseRow < top + height)
				m_DragOffset = mouseRow - top;
			else
				m_ViewTop = Clamp((int)m_ViewTop + (mouseRow < top ? -(int)m_VisibleRows : (int)m_VisibleRows), range);
		}
		else if (m_DragOffset >= 0 && mouseRow != oldMouseRow && height < (int)m_VisibleRows)
		{
			int travel = m_VisibleRows - height;
			int offset = Clamp(m_DragOffset, height - 1);
			int top = Clamp(mouseRow - offset, travel);
			m_ViewTop = (top * range + travel / 2) / travel;
		}
	}
	m_LeftDown = leftDown;

	if (m_ViewTop != oldView)
		Render();
	else
	{
		int newCell = MouseCell();
		if (newCell == oldCell)
			return;
		if (oldCell >= 0)
			m_VideoMemory[oldCell] ^= 0x7000;
		m_VideoMemory[newCell] ^= 0x7000;
	}
}

void CRT::Render()
{
	int thumbTop = ThumbTop();
	int thumbEnd = thumbTop + ThumbHeight();
	for (unsigned int row = 0; row < m_VisibleRows; ++row)
	{
		unsigned int line = m_ViewTop + row;
		const unsigned short* cells = line < m_RowCount ? Row(line) : 0;
		volatile unsigned short* screen = m_VideoMemory + row * COLUMNS;
		for (unsigned int col = 0; col < TEXT_COLUMNS; ++col)
			screen[col] = cells ? cells[col] : BLANK;
		const bool thumb = (int)row >= thumbTop && (int)row < thumbEnd;
		screen[TEXT_COLUMNS] = thumb ? 0x0BDB : 0x08B0;
	}
	int mouseCell = MouseCell();
	if (mouseCell >= 0)
		m_VideoMemory[mouseCell] ^= 0x7000;
	UpdateCursor();
}

void CRT::UpdateCursor()
{
	const bool show = m_ViewTop == LatestTop();
	IOPort::OutByte(VIDEO_ADDR_PORT, 0x0A);
	unsigned char scanStart = IOPort::InByte(VIDEO_DATA_PORT);
	IOPort::OutByte(VIDEO_DATA_PORT, show ? (scanStart & ~0x20) : (scanStart | 0x20));
	if (!show)
		return;

	unsigned short position = (m_RowCount - 1 - m_ViewTop) * COLUMNS + m_CursorX;
	IOPort::OutByte(VIDEO_ADDR_PORT, 0x0E);
	IOPort::OutByte(VIDEO_DATA_PORT, position >> 8);
	IOPort::OutByte(VIDEO_ADDR_PORT, 0x0F);
	IOPort::OutByte(VIDEO_DATA_PORT, position & 0xFF);
}
