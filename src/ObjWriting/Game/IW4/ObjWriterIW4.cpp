#include "ObjWriterIW4.h"

#include "Game/IW4/FX/FxEffectDefDumperIW4.h"
#include "Game/IW4/FX/ImpactTableDumperIW4.h"
#include "Game/IW4/Font/FontDumperIW4.h"
#include "Game/IW4/Image/ImageDumperIW4.h"
#include "Game/IW4/Maps/MapEntsDumperIW4.h"
#include "Game/IW4/Material/MaterialJsonDumperIW4.h"
#include "Game/IW4/Sound/SndAliasListCsvDumperIW4.h"
#include "Game/IW4/Techset/PixelShaderDumperIW4.h"
#include "Game/IW4/Techset/TechsetDumperIW4.h"
#include "Game/IW4/Techset/VertexDeclJsonDumperIW4.h"
#include "Game/IW4/Techset/VertexShaderDumperIW4.h"
#include "Game/IW4/Tracer/TracerDumperIW4.h"
#include "Game/IW4/Vehicle/VehicleDumperIW4.h"
#include "Game/IW4/XAnim/XAnimDumperIW4.h"
#include "Game/IW4/XModel/XModelDumperIW4.h"
#include "Leaderboard/LeaderboardJsonDumperIW4.h"
#include "LightDef/LightDefDumperIW4.h"
#include "Localize/LocalizeDumperIW4.h"
#include "Maps/AddonMapEntsDumperIW4.h"
#include "Maps/D3DBspDumperIW4.h"
#include "Menu/MenuDumperIW4.h"
#include "Menu/MenuListDumperIW4.h"
#include "PhysCollmap/PhysCollmapDumperIW4.h"
#include "PhysCollmap/PhysCollmapJsonDumperIW4.h"
#include "PhysPreset/PhysPresetInfoStringDumperIW4.h"
#include "RawFile/RawFileDumperIW4.h"
#include "Sound/LoadedSoundDumperIW4.h"
#include "Sound/SndCurveDumperIW4.h"
#include "StringTable/StringTableDumperIW4.h"
#include "StructuredDataDef/StructuredDataDefDumperIW4.h"
#include "Weapon/WeaponDumperIW4.h"

using namespace IW4;

void ObjWriter::RegisterAssetDumpers([[maybe_unused]] AssetDumpingContext& context)
{
    RegisterAssetDumper(std::make_unique<phys_preset::InfoStringDumperIW4>());
    RegisterAssetDumper(std::make_unique<fx::EffectDefDumperIW4>());
    RegisterAssetDumper(std::make_unique<fx::ImpactTableDumperIW4>());
    RegisterAssetDumper(std::make_unique<techset::VertexDeclJsonDumperIW4>());
    RegisterAssetDumper(std::make_unique<phys_collmap::DumperIW4>());
    RegisterAssetDumper(std::make_unique<phys_collmap::JsonDumperIW4>());
    RegisterAssetDumper(std::make_unique<xanim::DumperIW4>());
    RegisterAssetDumper(std::make_unique<xmodel::DumperIW4>());
    RegisterAssetDumper(std::make_unique<material::JsonDumperIW4>());
    RegisterAssetDumper(std::make_unique<techset::PixelShaderDumperIW4>());
    RegisterAssetDumper(std::make_unique<techset::VertexShaderDumperIW4>());
    RegisterAssetDumper(std::make_unique<techset::DumperIW4>(false));
    RegisterAssetDumper(std::make_unique<image::DumperIW4>());
    RegisterAssetDumper(std::make_unique<sound::CsvDumperIW4>());
    RegisterAssetDumper(std::make_unique<sound_curve::DumperIW4>());
    RegisterAssetDumper(std::make_unique<sound::LoadedSoundDumperIW4>());
    RegisterAssetDumper(std::make_unique<map_ents::DumperIW4>());
    RegisterAssetDumper(std::make_unique<map_d3dbsp::DumperIW4>());
    RegisterAssetDumper(std::make_unique<light_def::DumperIW4>());
    RegisterAssetDumper(std::make_unique<font::JsonDumperIW4>());
    RegisterAssetDumper(std::make_unique<menu::MenuListDumperIW4>());
    RegisterAssetDumper(std::make_unique<menu::MenuDumperIW4>());
    RegisterAssetDumper(std::make_unique<localize::DumperIW4>());
    RegisterAssetDumper(std::make_unique<weapon::DumperIW4>());
    RegisterAssetDumper(std::make_unique<raw_file::DumperIW4>());
    RegisterAssetDumper(std::make_unique<string_table::DumperIW4>());
    RegisterAssetDumper(std::make_unique<leaderboard::JsonDumperIW4>());
    RegisterAssetDumper(std::make_unique<structured_data_def::DumperIW4>());
    RegisterAssetDumper(std::make_unique<tracer::DumperIW4>());
    RegisterAssetDumper(std::make_unique<vehicle::DumperIW4>());
    RegisterAssetDumper(std::make_unique<addon_map_ents::DumperIW4>());
}
