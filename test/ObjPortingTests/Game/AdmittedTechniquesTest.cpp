#include "Game/IW3IW4/Material/AdmittedTechniques.h"
#include "Game/IW4/IW4.h"
#include "PortingTestUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstring>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace porting_test;

namespace
{
    constexpr auto ADMITTED = "wc_unlit_falloff_add_lin";

    struct Programs
    {
        std::vector<unsigned> m_vertex{0xfffe0300u, 1u, 2u, 0x0000ffffu};
        std::vector<unsigned> m_pixel{0xffff0300u, 3u, 4u, 0x0000ffffu};
    };

    struct Fixture
    {
        std::unique_ptr<Zone> m_stock;
        std::unique_ptr<Zone> m_common;
        std::unique_ptr<Zone> m_holder;
    };

    IW4::MaterialVertexShader* VertexShader(Zone& zone, const char* name, const std::vector<unsigned>* program)
    {
        auto* shader = zone.Memory().Alloc<IW4::MaterialVertexShader>();
        shader->name = zone.Memory().Dup(name);
        if (program)
        {
            auto* words = zone.Memory().Alloc<unsigned>(program->size());
            std::memcpy(words, program->data(), program->size() * sizeof(unsigned));
            shader->prog.loadDef.program = words;
            shader->prog.loadDef.programSize = static_cast<std::uint16_t>(program->size());
            zone.m_pools.AddAsset(IW4::ASSET_TYPE_VERTEXSHADER, name, shader, {}, {}, {});
        }
        return shader;
    }

    IW4::MaterialPixelShader* PixelShader(Zone& zone, const char* name, const std::vector<unsigned>* program)
    {
        auto* shader = zone.Memory().Alloc<IW4::MaterialPixelShader>();
        shader->name = zone.Memory().Dup(name);
        if (program)
        {
            auto* words = zone.Memory().Alloc<unsigned>(program->size());
            std::memcpy(words, program->data(), program->size() * sizeof(unsigned));
            shader->prog.loadDef.program = words;
            shader->prog.loadDef.programSize = static_cast<std::uint16_t>(program->size());
            zone.m_pools.AddAsset(IW4::ASSET_TYPE_PIXELSHADER, name, shader, {}, {}, {});
        }
        return shader;
    }

    IW4::MaterialVertexDeclaration* Declaration(Zone& zone, const char* name, const bool full, const unsigned char normalDest)
    {
        auto* declaration = zone.Memory().Alloc<IW4::MaterialVertexDeclaration>();
        declaration->name = zone.Memory().Dup(name);
        if (full)
        {
            declaration->streamCount = 2;
            declaration->routing.data[0] = {.source = 0, .dest = 0};
            declaration->routing.data[1] = {.source = 3, .dest = normalDest};
            zone.m_pools.AddAsset(IW4::ASSET_TYPE_VERTEXDECL, name, declaration, {}, {}, {});
        }
        return declaration;
    }

    IW4::MaterialTechniqueSet* Techset(Zone& zone,
                                       const char* name,
                                       IW4::MaterialVertexDeclaration* declaration,
                                       IW4::MaterialVertexShader* vertexShader,
                                       IW4::MaterialPixelShader* pixelShader,
                                       const unsigned codeConst,
                                       const unsigned codeSampler)
    {
        auto& memory = zone.Memory();
        auto* args = memory.Alloc<IW4::MaterialShaderArgument>(2);
        args[0].type = IW4::MTL_ARG_CODE_VERTEX_CONST;
        args[0].dest = 0;
        args[0].u.codeConst = {.index = static_cast<std::uint16_t>(codeConst), .firstRow = 0, .rowCount = 4};
        args[1].type = IW4::MTL_ARG_CODE_PIXEL_SAMPLER;
        args[1].dest = 1;
        args[1].u.codeSampler = codeSampler;

        auto* technique = memory.Alloc<IW4::MaterialTechnique>();
        technique->name = memory.Dup(std::format("{}_technique", name).c_str());
        technique->passCount = 1;
        technique->passArray[0] = {.vertexDecl = declaration,
                                   .vertexShader = vertexShader,
                                   .pixelShader = pixelShader,
                                   .perPrimArgCount = 1,
                                   .perObjArgCount = 1,
                                   .stableArgCount = 0,
                                   .customSamplerFlags = 0,
                                   .args = args};

        auto* techset = memory.Alloc<IW4::MaterialTechniqueSet>();
        techset->name = memory.Dup(name);
        techset->techniques[IW4::TECHNIQUE_LIT] = technique;
        techset->techniques[IW4::TECHNIQUE_EMISSIVE] = technique;
        zone.m_pools.AddAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, name, techset, {}, {}, {});
        return techset;
    }

    struct Variation
    {
        std::vector<unsigned> m_holder_vertex = Programs().m_vertex;
        std::vector<unsigned> m_common_pixel = Programs().m_pixel;
        unsigned char m_common_normal_dest = 5;
        unsigned m_code_const = 12;
        unsigned m_code_sampler = 6;
        bool m_stock_declaration = true;
        bool m_stock_has_techset = false;
    };

    Fixture CreateFixture(const Variation& variation)
    {
        const Programs programs;
        Fixture fixture{.m_stock = CreateSourceZone(GameId::IW4, "stock_mp"),
                        .m_common = CreateSourceZone(GameId::IW4, "common"),
                        .m_holder = CreateSourceZone(GameId::IW4, "holder")};

        auto* stockDeclaration = variation.m_stock_declaration ? Declaration(*fixture.m_stock, "ppcc0", true, 5) : nullptr;
        auto* stockVertex = VertexShader(*fixture.m_stock, "vertcol_fog", &programs.m_vertex);
        auto* stockPixel = PixelShader(*fixture.m_stock, "vertcol_add", &programs.m_pixel);
        Techset(*fixture.m_stock, "effect_screen_mp", stockDeclaration ? stockDeclaration : Declaration(*fixture.m_stock, "other", true, 5), stockVertex, stockPixel, 12, 6);
        if (variation.m_stock_has_techset)
            Techset(*fixture.m_stock, ADMITTED, stockDeclaration, stockVertex, stockPixel, 12, 6);

        Declaration(*fixture.m_common, "ppcc0", true, variation.m_common_normal_dest);
        PixelShader(*fixture.m_common, "vertcol_add", &variation.m_common_pixel);

        Techset(*fixture.m_holder,
                ADMITTED,
                Declaration(*fixture.m_holder, ",ppcc0", false, 0),
                VertexShader(*fixture.m_holder, "vertcol_fog", &variation.m_holder_vertex),
                PixelShader(*fixture.m_holder, ",vertcol_add", nullptr),
                variation.m_code_const,
                variation.m_code_sampler);
        return fixture;
    }

    std::expected<std::unique_ptr<Zone>, std::string> Admit(const Fixture& fixture)
    {
        const std::vector<const Zone*> techniqueZones{fixture.m_common.get(), fixture.m_holder.get()};
        return porting::iw3_iw4::CreateAdmittedTechniqueZone(porting::DestinationStock({fixture.m_stock.get()}), techniqueZones);
    }

    TEST_CASE("An admitted technique set takes its programs and declarations from the destination stock", "[porting][iw4][techset][admitted]")
    {
        const auto fixture = CreateFixture({});
        const auto admitted = Admit(fixture);
        REQUIRE(admitted);
        const auto* asset = (*admitted)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, ADMITTED);
        REQUIRE(asset);
        const auto& techset = *static_cast<const IW4::MaterialTechniqueSet*>(asset->m_ptr);
        CHECK(std::string(techset.name) == ADMITTED);
        REQUIRE(techset.techniques[IW4::TECHNIQUE_LIT]);
        CHECK(techset.techniques[IW4::TECHNIQUE_LIT] == techset.techniques[IW4::TECHNIQUE_EMISSIVE]);

        const auto& pass = techset.techniques[IW4::TECHNIQUE_LIT]->passArray[0];
        CHECK(pass.vertexShader == fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXSHADER, "vertcol_fog")->m_ptr);
        CHECK(pass.pixelShader == fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_PIXELSHADER, "vertcol_add")->m_ptr);
        CHECK(pass.vertexDecl == fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXDECL, "ppcc0")->m_ptr);

        const auto* holder = static_cast<const IW4::MaterialTechniqueSet*>(fixture.m_holder->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, ADMITTED)->m_ptr);
        CHECK(&techset != holder);
        CHECK(std::string(holder->techniques[IW4::TECHNIQUE_LIT]->passArray[0].pixelShader->name) == ",vertcol_add");
    }

    TEST_CASE("A technique set the destination stock holds or the technique zones lack is not admitted", "[porting][iw4][techset][admitted]")
    {
        const auto held = Admit(CreateFixture({.m_stock_has_techset = true}));
        REQUIRE(held);
        CHECK(!(*held)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, ADMITTED));

        auto fixture = CreateFixture({});
        const std::vector<const Zone*> withoutHolder{fixture.m_common.get()};
        const auto absent = porting::iw3_iw4::CreateAdmittedTechniqueZone(porting::DestinationStock({fixture.m_stock.get()}), withoutHolder);
        REQUIRE(absent);
        CHECK(!(*absent)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, ADMITTED));
    }

    TEST_CASE("Technique sets whose programs, declarations or code sources the destination stock doesn't back are refused", "[porting][iw4][techset][admitted]")
    {
        auto otherVertex = Programs().m_vertex;
        otherVertex[2] = 9u;
        auto otherPixel = Programs().m_pixel;
        otherPixel.emplace_back(0u);

        const auto [variation, error] = GENERATE_COPY(
            std::pair{Variation{.m_holder_vertex = otherVertex}, std::string(R"(the vertex shader of pass 0 of technique "wc_unlit_falloff_add_lin_technique": "vertcol_fog" differs from the destination stock's program of that name)")},
            std::pair{Variation{.m_common_pixel = otherPixel}, std::string(R"(the pixel shader of pass 0 of technique "wc_unlit_falloff_add_lin_technique": "vertcol_add" differs from the destination stock's program of that name)")},
            std::pair{Variation{.m_common_normal_dest = 7}, std::string(R"(the vertex declaration of pass 0 of technique "wc_unlit_falloff_add_lin_technique": "ppcc0" routes its streams differently from the destination stock's)")},
            std::pair{Variation{.m_stock_declaration = false}, std::string(R"(the vertex declaration of pass 0 of technique "wc_unlit_falloff_add_lin_technique": "ppcc0" is in no zone of the destination stock)")},
            std::pair{Variation{.m_code_const = 99}, std::string(R"(argument 0 of pass 0 of technique "wc_unlit_falloff_add_lin_technique" reads code source 99 of type 3, which no technique of the destination stock reads)")},
            std::pair{Variation{.m_code_sampler = 31}, std::string(R"(argument 1 of pass 0 of technique "wc_unlit_falloff_add_lin_technique" reads code source 31 of type 4, which no technique of the destination stock reads)")});
        CAPTURE(error);

        const auto admitted = Admit(CreateFixture(variation));
        REQUIRE(!admitted);
        CHECK(admitted.error() == std::format(R"(technique set "wc_unlit_falloff_add_lin" of zone "holder" can't be admitted: {})", error));
    }

    TEST_CASE("The unlit model set without fog is composed from the stock layout and the stock technique without fog", "[porting][iw4][techset][admitted]")
    {
        auto fixture = CreateFixture({});
        auto* declaration = static_cast<IW4::MaterialVertexDeclaration*>(fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXDECL, "ppcc0")->m_ptr);
        auto* vertex = static_cast<IW4::MaterialVertexShader*>(fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXSHADER, "vertcol_fog")->m_ptr);
        auto* pixel = static_cast<IW4::MaterialPixelShader*>(fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_PIXELSHADER, "vertcol_add")->m_ptr);
        auto* layout = Techset(*fixture.m_stock, "mc_unlit_blend_lin", declaration, vertex, pixel, 12, 6);
        auto* wireframe = Techset(*fixture.m_stock, "wireframe_holder", declaration, vertex, pixel, 12, 6)->techniques[IW4::TECHNIQUE_LIT];
        layout->techniques[IW4::TECHNIQUE_WIREFRAME_SOLID] = wireframe;
        auto* source = Techset(*fixture.m_stock, "mc_effect_blend_nofog", declaration, vertex, pixel, 12, 6);
        source->techniques[IW4::TECHNIQUE_UNLIT] = source->techniques[IW4::TECHNIQUE_LIT];
        source->techniques[IW4::TECHNIQUE_LIT] = nullptr;

        const auto admitted = Admit(fixture);
        if (!admitted)
            FAIL(admitted.error());
        const auto* asset = (*admitted)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_unlit_nofog");
        REQUIRE(asset);
        const auto& techset = *static_cast<const IW4::MaterialTechniqueSet*>(asset->m_ptr);
        CHECK(std::string(techset.name) == "mc_unlit_nofog");
        CHECK(!techset.techniques[IW4::TECHNIQUE_UNLIT]);
        REQUIRE(techset.techniques[IW4::TECHNIQUE_LIT]);
        CHECK(techset.techniques[IW4::TECHNIQUE_LIT] == techset.techniques[IW4::TECHNIQUE_EMISSIVE]);
        CHECK(std::string(techset.techniques[IW4::TECHNIQUE_LIT]->name) == "vertcol_simple_dtex");
        CHECK(techset.techniques[IW4::TECHNIQUE_LIT]->passArray[0].vertexShader == vertex);
        CHECK(techset.techniques[IW4::TECHNIQUE_LIT]->passArray[0].pixelShader == pixel);
        REQUIRE(techset.techniques[IW4::TECHNIQUE_WIREFRAME_SOLID]);
        CHECK(std::string(techset.techniques[IW4::TECHNIQUE_WIREFRAME_SOLID]->name) == wireframe->name);
        CHECK(std::string(source->techniques[IW4::TECHNIQUE_UNLIT]->name) == "mc_effect_blend_nofog_technique");
        CHECK(!(*admitted)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "wc_unlit_nofog"));
    }

    TEST_CASE("No unlit set without fog is composed when the destination stock lacks its layout or technique", "[porting][iw4][techset][admitted]")
    {
        auto fixture = CreateFixture({});
        auto* declaration = static_cast<IW4::MaterialVertexDeclaration*>(fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXDECL, "ppcc0")->m_ptr);
        auto* vertex = static_cast<IW4::MaterialVertexShader*>(fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_VERTEXSHADER, "vertcol_fog")->m_ptr);
        auto* pixel = static_cast<IW4::MaterialPixelShader*>(fixture.m_stock->m_pools.GetAsset(IW4::ASSET_TYPE_PIXELSHADER, "vertcol_add")->m_ptr);
        Techset(*fixture.m_stock, "mc_unlit_blend_lin", declaration, vertex, pixel, 12, 6);

        const auto admitted = Admit(fixture);
        if (!admitted)
            FAIL(admitted.error());
        CHECK(!(*admitted)->m_pools.GetAsset(IW4::ASSET_TYPE_TECHNIQUE_SET, "mc_unlit_nofog"));
    }
} // namespace
