from pathlib import Path
root=Path(__file__).resolve().parent
script=(root/'inventory.lua').read_text()
(root/'inventory.h').write_text('static const char inventoryScript[] = R"DI2INV('+script+')DI2INV";\n')
print('Embedded read-only inventory script')
