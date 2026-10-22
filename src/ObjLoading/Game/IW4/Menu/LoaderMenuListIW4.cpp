#include "LoaderMenuListIW4.h"

#include "Game/IW4/Menu/MenuConversionZoneStateIW4.h"
#include "Game/IW4/Menu/MenuConverterIW4.h"
#include "Menu/MenuLayoutDescription.h"
#include "ObjLoading.h"
#include "Parsing/Menu/MenuFileReader.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <istream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

using namespace IW4;

namespace
{
    std::unique_ptr<menu::ParsingResult>
        ParseMenuFile(std::istream& stream, const std::string& menuFileName, const menu::MenuAssetZoneState& zoneState, ISearchPath& searchPath)
    {
        menu::MenuFileReader reader(stream,
                                    menuFileName,
                                    menu::FeatureLevel::IW4,
                                    searchPath);

        reader.IncludeZoneState(zoneState);
        reader.SetPermissiveMode(ObjLoading::Configuration.MenuPermissiveParsing);

        return reader.ReadMenuFile();
    }

    bool AddLayoutDescription(const menu::CommonMenuDef& commonMenu, AssetCreationContext& context, MemoryManager& memory)
    {
        const auto assetName = menu::GetLayoutDescriptionName(commonMenu.m_name);
        const auto description = menu::CreateLayoutDescription(commonMenu);

        auto* rawFile = memory.Alloc<RawFile>();
        rawFile->name = memory.Dup(assetName.c_str());
        rawFile->compressedLen = 0;
        rawFile->len = static_cast<int>(description.size());
        rawFile->data.buffer = memory.Dup(description.c_str());

        if (!context.AddAsset<AssetRawFile>(assetName, rawFile))
        {
            con::error("Failed to add the layout description of menu \"{}\"", commonMenu.m_name);
            return false;
        }

        return true;
    }

    bool ProcessParsedResults(const std::string& fileName,
                              AssetCreationContext& context,
                              menu::ParsingResult& parsingResult,
                              menu::MenuAssetZoneState& zoneState,
                              MenuConversionZoneState& conversionState,
                              MemoryManager& memory,
                              ISearchPath& searchPath,
                              std::vector<menuDef_t*>& menus,
                              std::vector<XAssetInfo<menuDef_t>*>& addedMenus,
                              const std::function<bool(size_t)>& loadBefore = {})
    {
        const auto menuCount = parsingResult.m_menus.size();
        const auto functionCount = parsingResult.m_functions.size();
        const auto menuLoadCount = parsingResult.m_menus_to_load.size();
        auto totalItemCount = 0uz;
        for (const auto& menu : parsingResult.m_menus)
            totalItemCount += menu->m_items.size();

        con::info("Successfully read menu file \"{}\" ({} loads, {} menus, {} functions, {} items)",
                  fileName,
                  menuLoadCount,
                  menuCount,
                  functionCount,
                  totalItemCount);

        std::vector<std::string> functionNames;
        functionNames.reserve(parsingResult.m_functions.size());
        for (auto& function : parsingResult.m_functions)
        {
            functionNames.emplace_back(function->m_name);
            zoneState.AddFunction(std::move(function));
        }

        if (!functionNames.empty())
        {
            const auto functionConverter = IMenuConverter::Create(true, searchPath, memory, context);
            for (const auto& functionName : functionNames)
            {
                if (!functionConverter->ConvertFunction(functionName))
                {
                    con::error("Failed to convert function \"{}\" of menu file \"{}\"", functionName, fileName);
                    return false;
                }
            }
        }

        std::vector<XAssetInfo<menuDef_t>*> allMenusOfFile;
        allMenusOfFile.reserve(parsingResult.m_menus.size());

        for (auto menuIndex = 0uz; menuIndex < parsingResult.m_menus.size(); menuIndex++)
        {
            if (loadBefore && !loadBefore(menuIndex))
                return false;

            auto& commonMenu = parsingResult.m_menus[menuIndex];
            auto converter = IMenuConverter::Create(true, searchPath, memory, context);

            auto* menuAsset = memory.Alloc<menuDef_t>();
            AssetRegistration<AssetMenu> menuRegistration(commonMenu->m_name, menuAsset);

            if (!converter->ConvertMenu(*commonMenu, *menuAsset, menuRegistration))
            {
                con::error("Failed to convert menu file \"{}\"", commonMenu->m_name);
                return false;
            }

            if (commonMenu->m_layout_version && !AddLayoutDescription(*commonMenu, context, memory))
                return false;

            if (const auto residueFile = searchPath.Open(std::format("menus/{}.residue", commonMenu->m_name)); residueFile.IsOpen())
            {
                std::uintptr_t parent = 0u;
                residueFile.m_stream->read(reinterpret_cast<char*>(&parent), sizeof(parent));
                for (auto itemIndex = 0; itemIndex < menuAsset->itemCount; itemIndex++)
                    menuAsset->items[itemIndex]->parent = reinterpret_cast<menuDef_t*>(parent);

                for (auto itemIndex = 0; itemIndex < menuAsset->itemCount; itemIndex++)
                {
                    std::uintptr_t typeData = 0u;
                    if (!residueFile.m_stream->read(reinterpret_cast<char*>(&typeData), sizeof(typeData)))
                        break;

                    if (typeData != 0u)
                        menuAsset->items[itemIndex]->typeData.data = reinterpret_cast<void*>(typeData);
                }
            }

            menus.emplace_back(menuAsset);
            auto* menuAssetInfo = context.AddAsset(std::move(menuRegistration));

            if (menuAssetInfo)
            {
                allMenusOfFile.emplace_back(menuAssetInfo);
                addedMenus.emplace_back(menuAssetInfo);
            }

            zoneState.AddMenu(std::move(commonMenu));
        }

        // Register this file with all loaded menus
        conversionState.AddLoadedFile(fileName, std::move(allMenusOfFile));

        return true;
    }

    void SeedSupportingData(MenuConversionZoneState& conversionState, ISearchPath& searchPath)
    {
        if (conversionState.m_supporting_data_seeded)
            return;

        conversionState.m_supporting_data_seeded = true;

        const auto file = searchPath.Open("menus/supportingdata.residue");
        if (!file.IsOpen())
            return;

        const auto readStrings = [&file]
        {
            std::vector<std::string> strings;
            std::uint32_t count = 0u;
            if (!file.m_stream->read(reinterpret_cast<char*>(&count), sizeof(count)))
                return strings;

            for (auto i = 0u; i < count; i++)
            {
                std::string value;
                if (!std::getline(*file.m_stream, value, '\0'))
                    break;

                strings.emplace_back(std::move(value));
            }

            return strings;
        };

        for (const auto& staticDvarName : readStrings())
            conversionState.AddStaticDvar(staticDvarName);
        for (const auto& str : readStrings())
            conversionState.AddString(str);

        std::uint32_t nullFunctionCount = 0u;
        if (!file.m_stream->read(reinterpret_cast<char*>(&nullFunctionCount), sizeof(nullFunctionCount)))
            return;

        for (auto i = 0u; i < nullFunctionCount; i++)
        {
            std::uint32_t index = 0u;
            if (!file.m_stream->read(reinterpret_cast<char*>(&index), sizeof(index)))
                break;

            conversionState.m_null_function_indices.emplace(index);
        }
    }

    class MenuListLoader final : public AssetCreator<AssetMenuList>
    {
    public:
        MenuListLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            std::vector<menuDef_t*> menus;
            AssetRegistration<AssetMenuList> registration(assetName);

            auto& zoneState = context.GetZoneAssetCreationState<menu::MenuAssetZoneState>();
            auto& conversionState = context.GetZoneAssetCreationState<MenuConversionZoneState>();
            SeedSupportingData(conversionState, m_search_path);

            std::deque<std::string> menuLoadQueue;
            const auto alreadyLoadedMenuListFileMenus = conversionState.m_menus_by_filename.find(assetName);

            if (alreadyLoadedMenuListFileMenus == conversionState.m_menus_by_filename.end())
            {
                const auto file = m_search_path.Open(assetName);
                if (!file.IsOpen())
                    return AssetCreationResult::NoAction();

                const auto menuListResult = ParseMenuFile(*file.m_stream, assetName, zoneState, m_search_path);
                if (menuListResult)
                {
                    const auto& menusToLoad = menuListResult->m_menus_to_load;
                    const auto& positions = menuListResult->m_menus_to_load_positions;
                    auto nextLoad = 0uz;
                    const auto loadBefore =
                        [this, &nextLoad, &menusToLoad, &positions, &context, &zoneState, &conversionState, &menus, &registration](const size_t menuIndex)
                    {
                        for (; nextLoad < menusToLoad.size() && nextLoad < positions.size() && positions[nextLoad] <= menuIndex; nextLoad++)
                        {
                            if (!LoadMenuFileFromQueue(menusToLoad[nextLoad], context, zoneState, conversionState, menus, registration))
                                return false;
                        }

                        return true;
                    };

                    std::vector<XAssetInfo<menuDef_t>*> addedMenus;
                    if (!ProcessParsedResults(
                            assetName, context, *menuListResult, zoneState, conversionState, m_memory, m_search_path, menus, addedMenus, loadBefore))
                        return AssetCreationResult::Failure();
                    for (auto* menu : addedMenus)
                        registration.AddDependency(menu);

                    for (; nextLoad < menusToLoad.size(); nextLoad++)
                        menuLoadQueue.emplace_back(menusToLoad[nextLoad]);

                    zoneState.AddMenusToLoad(assetName, std::move(menuListResult->m_menus_to_load));
                }
                else
                    return AssetCreationResult::Failure();
            }
            else
            {
                static const std::vector<std::string> noMenusToLoad;
                static const std::vector<size_t> noPositions;
                const auto foundMenusToLoad = conversionState.m_menus_to_load_by_filename.find(assetName);
                const auto& menusToLoad = foundMenusToLoad != conversionState.m_menus_to_load_by_filename.end() ? foundMenusToLoad->second : noMenusToLoad;
                const auto foundPositions = conversionState.m_menus_to_load_positions_by_filename.find(assetName);
                const auto& positions = foundPositions != conversionState.m_menus_to_load_positions_by_filename.end() ? foundPositions->second : noPositions;

                auto nextLoad = 0uz;
                const auto& fileMenus = alreadyLoadedMenuListFileMenus->second;
                for (auto menuIndex = 0uz; menuIndex < fileMenus.size(); menuIndex++)
                {
                    for (; nextLoad < menusToLoad.size() && nextLoad < positions.size() && positions[nextLoad] <= menuIndex; nextLoad++)
                    {
                        if (!LoadMenuFileFromQueue(menusToLoad[nextLoad], context, zoneState, conversionState, menus, registration))
                            return AssetCreationResult::Failure();
                    }

                    menus.emplace_back(fileMenus[menuIndex]->Asset());
                    registration.AddDependency(fileMenus[menuIndex]);
                }

                for (; nextLoad < menusToLoad.size(); nextLoad++)
                    menuLoadQueue.emplace_back(menusToLoad[nextLoad]);
            }

            while (!menuLoadQueue.empty())
            {
                const auto& menuFileToLoad = menuLoadQueue.front();

                if (!LoadMenuFileFromQueue(menuFileToLoad, context, zoneState, conversionState, menus, registration))
                    return AssetCreationResult::Failure();

                menuLoadQueue.pop_front();
            }

            auto* menuListAsset = m_memory.Alloc<MenuList>();
            menuListAsset->name = m_memory.Dup(assetName.c_str());
            registration.SetAsset(menuListAsset);

            CreateMenuListAsset(*menuListAsset, menus);

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

        void FinalizeZone(AssetCreationContext& context) override
        {
            context.GetZoneAssetCreationState<MenuConversionZoneState>().FinalizeSupportingData();
        }

    private:
        bool LoadMenuFileFromQueue(const std::string& menuFilePath,
                                   AssetCreationContext& context,
                                   menu::MenuAssetZoneState& zoneState,
                                   MenuConversionZoneState& conversionState,
                                   std::vector<menuDef_t*>& menus,
                                   AssetRegistration<AssetMenuList>& registration) const
        {
            const auto alreadyLoadedMenuFile = conversionState.m_menus_by_filename.find(menuFilePath);
            if (alreadyLoadedMenuFile != conversionState.m_menus_by_filename.end() && alreadyLoadedMenuFile->second.empty())
            {
                if (auto* menu = context.LoadDependency<AssetMenu>(fs::path(menuFilePath).stem().string()))
                {
                    menus.emplace_back(menu->Asset());
                    registration.AddDependency(menu);
                }
                return true;
            }

            if (alreadyLoadedMenuFile != conversionState.m_menus_by_filename.end())
            {
                con::debug("Already loaded \"{}\", skipping", menuFilePath);
                for (auto* menu : alreadyLoadedMenuFile->second)
                {
                    menus.emplace_back(menu->Asset());
                    registration.AddDependency(menu);
                }
                return true;
            }

            const auto file = m_search_path.Open(menuFilePath);
            if (!file.IsOpen())
            {
                const auto menuName = fs::path(menuFilePath).stem().string();
                auto* menu = context.LoadDependency<AssetMenu>(menuName);
                if (!menu)
                {
                    con::error("Could not open menu file \"{}\"", menuFilePath);
                    return false;
                }

                menus.emplace_back(menu->Asset());
                registration.AddDependency(menu);
                return true;
            }

            const auto menuFileResult = ParseMenuFile(*file.m_stream, menuFilePath, zoneState, m_search_path);
            if (menuFileResult)
            {
                std::vector<XAssetInfo<menuDef_t>*> addedMenus;
                if (!ProcessParsedResults(menuFilePath, context, *menuFileResult, zoneState, conversionState, m_memory, m_search_path, menus, addedMenus))
                    return false;
                for (auto* menu : addedMenus)
                    registration.AddDependency(menu);
                if (!menuFileResult->m_menus_to_load.empty())
                {
                    con::warn("Menu file has menus to load even though it is not a menu list, ignoring: \"{}\"", menuFilePath);
                    conversionState.m_menus_to_load_by_filename.emplace(menuFilePath, std::move(menuFileResult->m_menus_to_load));
                    conversionState.m_menus_to_load_positions_by_filename.emplace(menuFilePath, std::move(menuFileResult->m_menus_to_load_positions));
                }

                return true;
            }
            else
                con::error("Could not read menu file \"{}\"", menuFilePath);

            return false;
        }

        void CreateMenuListAsset(MenuList& menuList, const std::vector<menuDef_t*>& menus) const
        {
            menuList.menuCount = static_cast<int>(menus.size());
            menuList.menus = m_memory.Alloc<menuDef_t*>(std::max(menus.size(), 1uz));
            for (auto i = 0; i < menuList.menuCount; i++)
                menuList.menus[i] = menus[i];
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };

    class MenuLoader final : public AssetCreator<AssetMenu>
    {
    public:
        MenuLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto fileName = std::format("ui_mp/{}.menu", assetName);

            auto& zoneState = context.GetZoneAssetCreationState<menu::MenuAssetZoneState>();
            auto& conversionState = context.GetZoneAssetCreationState<MenuConversionZoneState>();
            SeedSupportingData(conversionState, m_search_path);

            if (conversionState.m_menus_by_filename.contains(fileName))
                return AssetCreationResult::NoAction();

            const auto file = m_search_path.Open(fileName);
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            const auto menuFileResult = ParseMenuFile(*file.m_stream, fileName, zoneState, m_search_path);
            if (!menuFileResult)
            {
                con::error("Could not read menu file \"{}\"", fileName);
                return AssetCreationResult::Failure();
            }

            if (!menuFileResult->m_menus_to_load.empty())
                con::warn("Menu file has menus to load even though it is not a menu list, ignoring: \"{}\"", fileName);

            std::vector<menuDef_t*> menus;
            std::vector<XAssetInfo<menuDef_t>*> addedMenus;
            if (!ProcessParsedResults(fileName, context, *menuFileResult, zoneState, conversionState, m_memory, m_search_path, menus, addedMenus))
                return AssetCreationResult::Failure();

            for (auto* menu : addedMenus)
            {
                if (menu->m_name == assetName)
                    return AssetCreationResult::Success(menu);
            }

            con::error("Menu file \"{}\" does not define a menu named \"{}\"", fileName, assetName);
            return AssetCreationResult::Failure();
        }

    private:
        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace menu
{
    std::unique_ptr<AssetCreator<AssetMenuList>> CreateMenuListLoaderIW4(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<MenuListLoader>(memory, searchPath);
    }

    std::unique_ptr<AssetCreator<AssetMenu>> CreateMenuLoaderIW4(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<MenuLoader>(memory, searchPath);
    }
} // namespace menu
