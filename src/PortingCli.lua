PortingCli = {}

function PortingCli:include(includes)
	if includes:handle(self:name()) then
		includedirs {
			path.join(ProjectFolder(), "PortingCli")
		}
	end
end

function PortingCli:link(links)

end

function PortingCli:use()
	dependson(self:name())
end

function PortingCli:name()
	return "PortingCli"
end

function PortingCli:project()
	local folder = ProjectFolder()
	local includes = Includes:create()
	local links = Links:create()

	project(self:name())
		targetdir(TargetDirectoryBin)
		targetname "Porter"
		location "%{wks.location}/src/%{prj.name}"
		kind "ConsoleApp"
		language "C++"

		files {
			path.join(folder, "PortingCli/**.h"),
			path.join(folder, "PortingCli/**.cpp")
		}

		self:include(includes)
		Utils:include(includes)
		ZoneLoading:include(includes)
		ZoneWriting:include(includes)
		ObjLoading:include(includes)
		ObjPorting:include(includes)

		links:linkto(Utils)
		links:linkto(ZoneLoading)
		links:linkto(ZoneWriting)
		links:linkto(ObjLoading)
		links:linkto(ObjPorting)
		links:linkall()
end
