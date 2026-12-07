include ../Makefile.inc

TARGET = ..\..\targets\objs

all		:	$(TARGET)\tty.o $(TARGET)\keyboard.o $(TARGET)\crt.o $(TARGET)\ps2mouse.o
			
$(TARGET)\tty.o	:	TTy.cpp $(INCLUDE)\TTy.h
	$(CC) $(CFLAGS) -I"$(INCLUDE)" -c $< -o $@

$(TARGET)\keyboard.o	:	Keyboard.cpp $(INCLUDE)\Keyboard.h
	$(CC) $(CFLAGS) -I"$(INCLUDE)" -c $< -o $@	

$(TARGET)\ps2mouse.o	:	PS2Mouse.cpp $(INCLUDE)\PS2Mouse.h
	$(CC) $(CFLAGS) -I"$(INCLUDE)" -c $< -o $@

$(TARGET)\crt.o	:	CRT.cpp $(INCLUDE)\CRT.h
	$(CC) $(CFLAGS) -I"$(INCLUDE)" -c $< -o $@
