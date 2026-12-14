ObjPorting = {}

function ObjPorting:include(includes)
	if includes:handle(self:name()) then
		ObjCommon:include(includes)
		Cryptography:include(includes)
		ObjImage:include(includes)
		ObjLoading:include(includes)
		ZoneCommon:include(includes)
		includedirs {
			path.join(ProjectFolder(), "ObjPorting")
		}
	end
end

function ObjPorting:link(links)
	links:add(self:name())
	links:linkto(Utils)
	links:linkto(ObjCommon)
	links:linkto(Cryptography)
	links:linkto(ObjImage)
	links:linkto(ObjLoading)
	links:linkto(ZoneCommon)
	links:linkto(stb)
end

function ObjPorting:use()
	
end

function ObjPorting:name()
	return "ObjPorting"
end

function ObjPorting:project()
	local folder = ProjectFolder()
	local includes = Includes:create()

	project(self:name())
        targetdir(TargetDirectoryLib)
		location "%{wks.location}/src/%{prj.name}"
		kind "StaticLib"
		language "C++"
		
		files {
			path.join(folder, "ObjPorting/**.h"), 
			path.join(folder, "ObjPorting/**.cpp")
		}
		
        vpaths {
			["*"] = {
				path.join(folder, "ObjPorting")
			}
		}

		ObjCommon:use()
		
		self:include(includes)
		Utils:include(includes)
		eigen:include(includes)
		zlib:include(includes)
end
