gsc_tool = {}

function gsc_tool:include(includes)
	if includes:handle(self:name()) then
		includedirs {
			path.join(ThirdPartyFolder(), "gsc-tool/include")
		}
	end
end

function gsc_tool:link(links)
	links:add(self:name())
	links:linkto(zlib)
end

function gsc_tool:use()
	
end

function gsc_tool:name()
	return "gsc-tool"
end

function gsc_tool:project()
	local folder = ThirdPartyFolder()
	local includes = Includes:create()

	project(self:name())
		targetdir(TargetDirectoryLib)
		location "%{wks.location}/thirdparty/%{prj.name}"
		kind "StaticLib"
		language "C++"

		files {
			path.join(folder, "gsc-tool/src/gsc/*.cpp"),
			path.join(folder, "gsc-tool/src/gsc/common/*.cpp"),
			path.join(folder, "gsc-tool/src/gsc/engine/iw5_pc*.cpp"),
			path.join(folder, "gsc-tool/src/utils/*.cpp")
		}

		self:include(includes)
		zlib:include(includes)

		warnings "off"
end
