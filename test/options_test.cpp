#include <gtest/gtest.h>

#include "engine/render/lighting_mode.hpp"
#include "options.h"

namespace devilution {
namespace {

OptionEntryEnum<LightingMode> MakeLightingOption()
{
	return OptionEntryEnum<LightingMode>("Lighting", OptionEntryFlags::None, "Lighting", "Lighting quality mode.",
	    LightingMode::Tile,
	    {
	        { LightingMode::Vertex, "Vertex" },
	        { LightingMode::Tile, "Tile" },
	        { LightingMode::TileSmooth, "Tile Smooth" },
	    });
}

TEST(OptionEntryEnumTest, UnfilteredListShowsAllEntries)
{
	OptionEntryEnum<LightingMode> option = MakeLightingOption();
	EXPECT_EQ(option.GetListSize(), 3U);
	EXPECT_EQ(option.GetListDescription(0), "Vertex");
	EXPECT_EQ(option.GetListDescription(1), "Tile");
	EXPECT_EQ(option.GetListDescription(2), "Tile Smooth");
	EXPECT_EQ(option.GetActiveListIndex(), 1U);
}

TEST(OptionEntryEnumTest, EntryFilterHidesEntriesAndRemapsIndices)
{
	OptionEntryEnum<LightingMode> option = MakeLightingOption();
	option.SetEntryFilter([](int mode) { return static_cast<LightingMode>(mode) != LightingMode::Vertex; });

	EXPECT_EQ(option.GetListSize(), 2U);
	EXPECT_EQ(option.GetListDescription(0), "Tile");
	EXPECT_EQ(option.GetListDescription(1), "Tile Smooth");
	EXPECT_EQ(option.GetActiveListIndex(), 0U);

	option.SetActiveListIndex(1);
	EXPECT_EQ(*option, LightingMode::TileSmooth);
	EXPECT_EQ(option.GetActiveListIndex(), 1U);
}

TEST(OptionEntryEnumTest, EntryFilterCanHideTrailingEntry)
{
	OptionEntryEnum<LightingMode> option = MakeLightingOption();
	option.SetEntryFilter([](int mode) { return static_cast<LightingMode>(mode) != LightingMode::TileSmooth; });

	EXPECT_EQ(option.GetListSize(), 2U);
	EXPECT_EQ(option.GetListDescription(0), "Vertex");
	EXPECT_EQ(option.GetListDescription(1), "Tile");
	EXPECT_EQ(option.GetActiveListIndex(), 1U);

	option.SetActiveListIndex(0);
	EXPECT_EQ(*option, LightingMode::Vertex);
}

TEST(OptionEntryEnumTest, HiddenActiveValueFallsBackToFirstVisibleIndex)
{
	OptionEntryEnum<LightingMode> option = MakeLightingOption();
	option.SetValue(LightingMode::Vertex);
	option.SetEntryFilter([](int mode) { return static_cast<LightingMode>(mode) != LightingMode::Vertex; });

	EXPECT_EQ(option.GetActiveListIndex(), 0U);
}

TEST(OptionEntryEnumTest, ClearingEntryFilterRestoresAllEntries)
{
	OptionEntryEnum<LightingMode> option = MakeLightingOption();
	option.SetEntryFilter([](int mode) { return static_cast<LightingMode>(mode) == LightingMode::Tile; });
	EXPECT_EQ(option.GetListSize(), 1U);

	option.SetEntryFilter(nullptr);
	EXPECT_EQ(option.GetListSize(), 3U);
	EXPECT_EQ(option.GetActiveListIndex(), 1U);
}

} // namespace
} // namespace devilution
