from pathlib import Path
root=Path(__file__).resolve().parent
text=(root/'virtualreader.lua').read_text()+'\n'+(root/'ui_runtime.lua').read_text()
(root/'ui_runtime.h').write_text('static const char uiRuntime[] = R"DI2UI('+text+')DI2UI";\n')
