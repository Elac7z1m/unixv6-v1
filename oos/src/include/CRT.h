#ifndef CRT_H
#define CRT_H

class TTy;

class CRT
{
public:
	static const unsigned int COLUMNS = 80;
	static const unsigned int SCREEN_ROWS = 25;
	static const unsigned int DEFAULT_ROWS = 15;

	static void CRTStart(TTy* tty, bool inputEcho);
	static void ClearScreen();
	static void Resize(unsigned int rows);
	static void MouseInput(int deltaX, int deltaY, int wheel, bool leftDown);

private:
	static const unsigned int VIDEO_ADDR_PORT = 0x3D4;
	static const unsigned int VIDEO_DATA_PORT = 0x3D5;
	static const unsigned int TEXT_COLUMNS = COLUMNS - 1;
	static const unsigned int HISTORY_ROWS = 256;
	static const unsigned int BUFFER_ROWS = HISTORY_ROWS + SCREEN_ROWS;
	static const unsigned short COLOR = 0x0F00;
	static const unsigned short BLANK = COLOR | ' ';
	static const int CELL_WIDTH = 9;
	static const int CELL_HEIGHT = 16;

	static unsigned short* Row(unsigned int row);
	static void ClearRow(unsigned int row);
	static void DiscardOldRows();
	static void NextLine();
	static void WriteChar(char ch);
	static void WriteEditableChar(char ch, unsigned int width);
	static void BackSpace();
	static unsigned int LatestTop();
	static int ThumbHeight();
	static int ThumbTop();
	static int MouseCell();
	static void Render();
	static void UpdateCursor();

	static volatile unsigned short* m_VideoMemory;
	static unsigned short m_Lines[BUFFER_ROWS][TEXT_COLUMNS];
	static unsigned int m_FirstRow;
	static unsigned int m_RowCount;
	static unsigned int m_ViewTop;
	static unsigned int m_VisibleRows;
	static unsigned int m_CursorX;
	static unsigned int m_EditEnd;
	static unsigned int m_EditCount;
	static bool m_Ready;
	static int m_MouseX;
	static int m_MouseY;
	static bool m_MouseVisible;
	static bool m_LeftDown;
	static int m_DragOffset;
};

#endif
