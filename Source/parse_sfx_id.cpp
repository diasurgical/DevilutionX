#include "parse_sfx_id.hpp"

#include <cstdint>
#include <unordered_map>

#include <magic_enum/magic_enum.hpp>

#include "data/file.hpp"
#include "data/record_reader.hpp"

namespace devilution {

namespace {

std::unordered_map<std::string, SfxID> AdditionalSfxIds;

} // namespace

void LoadAdditionalSfxIds()
{
	const std::string_view filename = "txtdata\\sound\\effects.tsv";
	DataFile dataFile = DataFile::loadOrDie(filename);
	dataFile.skipHeaderOrDie(filename);

	AdditionalSfxIds.clear();
	int16_t index = 0;
	for (DataFileRecord record : dataFile) {
		RecordReader reader { record, filename };
		std::string id;
		reader.readString("id", id);
		if (index > static_cast<int16_t>(SfxID::LAST))
			AdditionalSfxIds.emplace(std::move(id), static_cast<SfxID>(index));
		index++;
	}
}

std::expected<SfxID, std::string> ParseSfxId(std::string_view value)
{
	const std::optional<SfxID> enumValueOpt = magic_enum::enum_cast<SfxID>(value);
	if (enumValueOpt.has_value()) {
		return enumValueOpt.value();
	}
	if (const auto it = AdditionalSfxIds.find(std::string(value)); it != AdditionalSfxIds.end()) {
		return it->second;
	}
	return std::unexpected("Unknown enum value.");
}

} // namespace devilution
