CXXFLAGS = -nologo -O2 -MT -EHsc -std:c++20 -utf-8
LDLIBS   = user32.lib gdi32.lib gdiplus.lib windowsapp.lib dwmapi.lib

TARGET = out/main.exe
CLI = out/jbl.exe

all: $(TARGET) $(CLI)

$(TARGET): main.cpp | out
	cl $(CXXFLAGS) main.cpp -Fe:$@ -Fo:out/ -link -SUBSYSTEM:WINDOWS $(LDLIBS)

$(CLI): cli.cpp | out
	cl $(CXXFLAGS) cli.cpp -Fe:$@ -Fo:out/ -link windowsapp.lib

out:
	mkdir -p out

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf out

.PHONY: all run clean msi installer

msi: all
	wix build installer.wxs -arch x64 -ext WixToolset.UI.wixext -o out/jbl-switcher-installer-x86_64.msi

installer: msi
	wix build bundle.wxs -arch x64 -ext WixToolset.BootstrapperApplications.wixext -o out/jbl-switcher-installer-x86_64.exe
