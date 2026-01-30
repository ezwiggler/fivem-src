#include "resource.h"

#include "xorstr.hpp"

#include <format>
----------------------------------------------------------------------------------------------------------
namespace fx
{
ResourceImpl* Resource::get_impl()
{
	return (ResourceImpl*)&((uint64_t*)this)[0];
}

}