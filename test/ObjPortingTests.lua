ObjPortingTests = {}

function ObjPortingTests:include(includes)
	if includes:handle(self:name()) then
		includedirs {
			"%{wks.location}/src/ObjPorting",
			path.join(TestFolder(), "ObjPortingTests")
		}
	end
end

function ObjPortingTests:link(links)
	
end

function ObjPortingTests:use()
	
end

function ObjPortingTests:name()
    return "ObjPortingTests"
end

function ObjPortingTests:project()
	local folder = TestFolder()
	local includes = Includes:create()
	local links = Links:create()

	project(self:name())
        targetdir(TargetDirectoryTest)
		location "%{wks.location}/test/%{prj.name}"
		kind "ConsoleApp"
		language "C++"
		
		files {
			path.join(folder, "ObjPortingTests/**.h"), 
			path.join(folder, "ObjPortingTests/**.cpp")
		}
		
        vpaths {
			["*"] = {
				path.join(folder, "ObjPortingTests")
			}
		}
		
		self:include(includes)
		Catch2Common:include(includes)
		ObjCommonTestUtils:include(includes)
		Utils:include(includes)
		ZoneLoading:include(includes)
		lz4:include(includes)
		zlib:include(includes)
		ZoneWriting:include(includes)
		ObjCompiling:include(includes)
		ObjImage:include(includes)
		ObjLoading:include(includes)
		ObjPorting:include(includes)
		ObjWriting:include(includes)
		catch2:include(includes)

		links:linkto(ObjCommonTestUtils)
		links:linkto(Utils)
		links:linkto(ZoneLoading)
		links:linkto(ZoneWriting)
		links:linkto(ObjCompiling)
		links:linkto(ObjImage)
		links:linkto(ObjLoading)
		links:linkto(ObjPorting)
		links:linkto(ObjWriting)
		links:linkto(catch2)
		links:linkto(Catch2Common)
		links:linkall()
end
