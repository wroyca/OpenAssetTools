#include "MenuDumperIW5.h"

#include "MenuListDumperIW5.h"
#include "MenuWriterIW5.h"
#include "ObjWriting.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <vector>

using namespace IW5;

namespace
{
    std::string GetPathForMenu(menu::MenuDumpingZoneState* zoneState, const XAssetInfo<menuDef_t>& asset)
    {
        const auto menuDumpingState = zoneState->m_menu_dumping_state_map.find(asset.Asset());

        if (menuDumpingState == zoneState->m_menu_dumping_state_map.end())
            return std::format("ui_mp/{}.menu", asset.Asset()->window.name);

        return menuDumpingState->second.m_path;
    }

    bool HasSerializedTypeData(const int type)
    {
        switch (type)
        {
        case ITEM_TYPE_LISTBOX:
        case ITEM_TYPE_TEXT:
        case ITEM_TYPE_EDITFIELD:
        case ITEM_TYPE_NUMERICFIELD:
        case ITEM_TYPE_SLIDER:
        case ITEM_TYPE_YESNO:
        case ITEM_TYPE_BIND:
        case ITEM_TYPE_VALIDFILEFIELD:
        case ITEM_TYPE_DECIMALFIELD:
        case ITEM_TYPE_UPREDITFIELD:
        case ITEM_TYPE_EMAILFIELD:
        case ITEM_TYPE_PASSWORDFIELD:
        case ITEM_TYPE_MULTI:
        case ITEM_TYPE_DVARENUM:
        case ITEM_TYPE_NEWS_TICKER:
        case ITEM_TYPE_TEXT_SCROLL:
            return true;

        default:
            return false;
        }
    }

    void DumpSupportingDataResidue(AssetDumpingContext& context, const ExpressionSupportingData* supportingData)
    {
        if (!supportingData)
            return;

        std::vector<std::uint32_t> nullFunctions;
        for (auto i = 0; supportingData->uifunctions.functions && i < supportingData->uifunctions.totalFunctions; i++)
        {
            if (!supportingData->uifunctions.functions[i])
                nullFunctions.emplace_back(static_cast<std::uint32_t>(i));
        }

        if (supportingData->uiStrings.totalStrings <= 0 && supportingData->staticDvarList.numStaticDvars <= 0 && nullFunctions.empty())
            return;

        const auto residueFile = context.OpenAssetFile("menus/supportingdata.residue");
        if (!residueFile)
            return;

        const auto writeStrings = [&residueFile](const std::vector<const char*>& strings)
        {
            const auto count = static_cast<std::uint32_t>(strings.size());
            residueFile->write(reinterpret_cast<const char*>(&count), sizeof(count));
            for (const auto* str : strings)
            {
                const auto* value = str ? str : "";
                residueFile->write(value, static_cast<std::streamsize>(std::strlen(value) + 1u));
            }
        };

        std::vector<const char*> staticDvarNames;
        for (auto i = 0; i < supportingData->staticDvarList.numStaticDvars; i++)
        {
            const auto* staticDvar = supportingData->staticDvarList.staticDvars[i];
            staticDvarNames.emplace_back(staticDvar ? staticDvar->dvarName : nullptr);
        }
        writeStrings(staticDvarNames);

        std::vector<const char*> strings;
        for (auto i = 0; i < supportingData->uiStrings.totalStrings; i++)
            strings.emplace_back(supportingData->uiStrings.strings[i]);
        writeStrings(strings);

        const auto nullFunctionCount = static_cast<std::uint32_t>(nullFunctions.size());
        residueFile->write(reinterpret_cast<const char*>(&nullFunctionCount), sizeof(nullFunctionCount));
        residueFile->write(reinterpret_cast<const char*>(nullFunctions.data()), static_cast<std::streamsize>(nullFunctions.size() * sizeof(std::uint32_t)));
    }
} // namespace

namespace menu
{
    void MenuDumperIW5::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetMenu::Type>& asset)
    {
        const auto* menu = asset.Asset();
        auto* zoneState = context.GetZoneAssetDumperState<MenuDumpingZoneState>();

        if (!zoneState->m_supporting_data_checked)
        {
            zoneState->m_supporting_data_checked = true;
            DumpSupportingDataResidue(context, menu->data ? menu->data->expressionData : nullptr);
        }

        const auto hasParent = menu->itemCount > 0 && menu->items && menu->items[0] && menu->items[0]->parent;
        const unsigned char priority = menu->data ? menu->data->priority : 0u;
        if (hasParent || priority != 0u)
        {
            if (const auto residueFile = context.OpenAssetFile(std::format("menus/{}.residue", menu->window.name)))
            {
                residueFile->write(reinterpret_cast<const char*>(&priority), sizeof(priority));

                const auto parent = hasParent ? reinterpret_cast<std::uintptr_t>(menu->items[0]->parent) : 0u;
                residueFile->write(reinterpret_cast<const char*>(&parent), sizeof(parent));

                std::vector<std::uintptr_t> typeData(static_cast<size_t>(menu->itemCount));
                for (auto itemIndex = 0; itemIndex < menu->itemCount; itemIndex++)
                {
                    const auto* item = menu->items[itemIndex];
                    if (item && !HasSerializedTypeData(item->type))
                        typeData[itemIndex] = reinterpret_cast<std::uintptr_t>(item->typeData.data);
                }

                if (std::ranges::any_of(typeData,
                                        [](const std::uintptr_t value)
                                        {
                                            return value != 0u;
                                        }))
                    residueFile->write(reinterpret_cast<const char*>(typeData.data()), static_cast<std::streamsize>(typeData.size() * sizeof(std::uintptr_t)));
            }
        }

        if (ObjWriting::ShouldHandleAssetType(ASSET_TYPE_MENULIST))
        {
            // Make sure menu paths based on menu lists are created
            const auto menuListAssets = context.m_zone.m_pools.PoolAssets<AssetMenuList>();
            for (auto* menuListAsset : menuListAssets)
                CreateDumpingStateForMenuListIW5(zoneState, menuListAsset->Asset());
        }

        if (ObjWriting::ShouldHandleAssetType(ASSET_TYPE_MENULIST))
        {
            const auto menuDumpingState = zoneState->m_menu_dumping_state_map.find(menu);
            if (menuDumpingState != zoneState->m_menu_dumping_state_map.end() && menuDumpingState->second.m_alias_menu_list != nullptr)
                return;
        }

        const auto menuFilePath = GetPathForMenu(zoneState, asset);
        const auto assetFile = context.OpenAssetFile(menuFilePath);

        if (!assetFile)
            return;

        const auto menuWriter = CreateMenuWriterIW5(*assetFile, zoneState);

        menuWriter->Start();
        menuWriter->WriteMenu(*menu);
        menuWriter->End();
    }
} // namespace menu
