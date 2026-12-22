// The letters of the disc's three fonts for text in pictures, by a code of each
// letter's shape (shape_code in picture_reader.cpp). Worked out once from the US
// disc; the shapes themselves are not here.
#include "disc_letters.h"

#include <array>

namespace kf::text {
namespace {
// clang-format off
constexpr std::array<DiscLetter, 76> dialogue_letters = {{
    {0x031addf437a41fb2, u'1', 2}, {0x03429c5fdd691361, u'q', 0}, {0x08dbc0c8b6ff8b3b, u'Y', 0},
    {0x08f325d9c0f9ea1a, u'N', 1}, {0x114cd39df59eb27e, u'F', 0}, {0x13cc0586788bdbda, u'o', 0},
    {0x1452d11cce1dafb0, u'5', 0}, {0x17afc04a85d48a21, u't', 0}, {0x1a441bf5f021498e, u'p', 0},
    {0x1b43c102b3866ebc, u'.', 1}, {0x1c0105860c3ca7da, u'c', 0}, {0x1eb67d6033606417, u'e', 1},
    {0x207758eadfa53acc, u'W', 0}, {0x21905614092483c9, u'(', 2}, {0x247149833bd181c5, u'd', 0},
    {0x2a3ae08ad98fee02, u'B', 0}, {0x2aecf24da67d9bc8, u'b', 0}, {0x2f5a5ecfcb722800, u'T', 0},
    {0x2fbc16b1235f631f, u'v', 0}, {0x413759e7df729810, u'P', 1}, {0x41e6d21ec886fc23, u'C', 1},
    {0x4269e6a25e86f7ad, u'!', 3}, {0x43c0921ed4183323, u'O', 1}, {0x4788692519dab814, u'm', 0},
    {0x4a75971d740e3ca6, u'G', 1}, {0x4c8044a4b8621959, u'S', 0}, {0x5173b61b223277a8, u'?', 0},
    {0x531550de19fb0e0b, u'A', 0}, {0x56f686c4d1bf633f, u'D', 1}, {0x5c33be7987ff708a, u's', 0},
    {0x624eda2c531cecd9, u'y', 0}, {0x6311b8d2cf78b7e8, u'K', 1}, {0x647c7825595fb703, u'J', 1},
    {0x694a8a823a1f432a, u'h', 0}, {0x6b2fc171a441a5f6, u'R', 0}, {0x6c66a0944d46689b, u'3', 1},
    {0x6cfd4e599183ee62, u'k', 0}, {0x711e87b3d0c1c1e0, u'Q', 0}, {0x727f8709f4395c3f, u'j', 2},
    {0x72f69677a5d18a0d, u'u', 0}, {0x751c1ab83303be23, u'z', 1}, {0x7586c5c41e1ad75a, u'V', 0},
    {0x7db412a74ec0837b, u'w', 0}, {0x81b5229aec087cd5, u'0', 1}, {0x8aa18b023555c08b, u')', 2},
    {0x9263dc0ffb4cf114, u':', 2}, {0x9dc7fcc9a6441e12, u'r', 1}, {0x9f2733a80e3acde2, u'a', 0},
    {0x9fb189c533c61fb9, u't', 0}, {0xa63bd1e8f85df930, u',', 1}, {0xa89fc40a86d6aad1, u'L', 0},
    {0xaa3e58bd4ac5ab2b, u'e', 0}, {0xafc8f1d7404713dd, u'E', 1}, {0xb170269555cc7725, u'2', 0},
    {0xb2ce58bdb092302a, u'e', 0}, {0xbd5ea13304b3331f, u'M', 0}, {0xbd5ee13304b1aedf, u'M', 0},
    {0xbffffaf3fc12198d, u'\'', 1}, {0xc1fd5ae1c1037897, u'U', 0}, {0xc64684b9740c7c9d, u'B', 0},
    {0xc6b553f0f5d5e0e5, u'f', 1}, {0xca864a065e66203f, u'4', 0}, {0xd71a52e30ede908a, u'H', 0},
    {0xd7864cb869aa8a3e, u'"', 1}, {0xe163ad1cb932fb35, u'T', 1}, {0xe4b0dc44086f899b, u'-', 0},
    {0xeaa65c33f52ba426, u'n', 0}, {0xeb3598eabc6a643a, u'g', 0}, {0xf37507bdb4a6f770, u'i', 2},
    {0xf37907bdb4ddab70, u'i', 2}, {0xf661dcad127ee73e, u't', 0}, {0xf918a1bdf1c0f910, u'I', 3},
    {0xf918a3bdf1cea3a8, u'l', 2}, {0xf920a3bdf01c4ba8, u'l', 2}, {0xfac217ff1441ed8f, u'h', 0},
    {0xfe8dafaec1ae81e8, u'x', 1},
}};
constexpr std::array<DiscLetter, 66> sign_letters = {{
    {0x015edad9a5bea8eb, u'm', 1}, {0x0892c982e845fce7, u'K', 1}, {0x0d5327ddb3ad041a, u'a', 1},
    {0x0db397260269370e, u't', 2}, {0x119c1e7b7a0a5965, u'!', 4}, {0x179ca0a1b6e1fb1d, u'→', 1},
    {0x1b06317ee9ecf0bf, u'←', 1}, {0x1e56e2f9516be555, u'r', 2}, {0x25ad2d45f667784e, u'C', 1},
    {0x26b4d9c76b867627, u'c', 1}, {0x28abe2bc350327c5, u'G', 1}, {0x2bae384e909fb596, u'x', 0},
    {0x309034053adb222c, u'W', 1}, {0x3136a8637801dc18, u'R', 1}, {0x361194f56a87b3b2, u'\'', 1},
    {0x3705da3c6d77703c, u'U', 1}, {0x38fdfbc74c507741, u'd', 1}, {0x3bc0b6cd351336b1, u'D', 1},
    {0x44ecfc738c8e6a38, u'H', 1}, {0x4b6773bf1e3798a5, u'M', 0}, {0x4b6c781d2c22fb2d, u'B', 1},
    {0x4cdc3d618c738118, u',', 1}, {0x5081754b4cb809bc, u'F', 1}, {0x51087a8993b2e206, u'n', 1},
    {0x51872da81fa9a30e, u'V', 0}, {0x535c832c0674eda8, u'a', 1}, {0x54a6094ee34720c6, u'w', 1},
    {0x5b996d47ed6b9141, u'O', 1}, {0x5e0f3fb44e398786, u'y', 1}, {0x6d6343a91ee66ecb, u'b', 1},
    {0x6fca3ac8a2f91953, u'v', 1}, {0x774d6a4530350044, u'E', 1}, {0x79a3c27cf1265672, u'L', 1},
    {0x7c24052ba18fb691, u'.', 1}, {0x7fd57f21f3711ab2, u'Y', 0}, {0x8a5326a0dc07901e, u'g', 0},
    {0x8bcc63857b00ad2c, u'S', 1}, {0x8bd185bc48f7ac00, u'e', 1}, {0x8d5c087da7927ffa, u's', 1},
    {0x8e3e87373ed5a4f9, u'T', 1}, {0x8fb86446c6ab5956, u'A', 1}, {0x927addfc76aedfd4, u'1', 2},
    {0x94da988dbd8b93b1, u'3', 1}, {0x975228baa3bcfbd0, u'k', 1}, {0x9efabb6e862afc23, u'e', 1},
    {0xa94a64b6c1973aed, u'z', 0}, {0xbad5cec65b31a056, u'X', 0}, {0xbe472a2c4e6ec40b, u'P', 1},
    {0xc090a8ab2766c2d7, u'h', 1}, {0xc8382c79e6859310, u'-', 1}, {0xd667813c6520cfab, u'f', 2},
    {0xd8e6424486037780, u'7', 1}, {0xd98bf91cea0444a3, u'o', 1}, {0xdc3bba4d1fde3877, u'p', 1},
    {0xe2704758f5bbf1b4, u'4', 1}, {0xe47067693a8122c0, u'U', 0}, {0xe7392ea65702187e, u'h', 1},
    {0xeb0823da880f9ed2, u'6', 1}, {0xecd17c45ba74ab88, u'u', 1}, {0xede8f0bb256b1800, u'5', 1},
    {0xeff5e6c692bfb673, u'"', 1}, {0xf0b8a1b330a0b964, u'l', 4}, {0xf19cf9b33bc8cf84, u'i', 4},
    {0xf5873b9aa5334059, u'N', 1}, {0xf814569fd916837e, u's', 1}, {0xf81675e5318d39c6, u'2', 1},
}};
constexpr std::array<DiscLetter, 24> message_letters = {{
    {0x0110e8f3efaf0e99, u'A', 0}, {0x0e9a20ec56b7774c, u'G', 0}, {0x0ec5ffbe024fbdd0, u'O', 0},
    {0x102b5fbef4f0af10, u'C', 0}, {0x1a8975f6dcd8b454, u'T', 0}, {0x1e53f1bb4f80c31a, u'B', 0},
    {0x1e5884f7aef840ce, u'\'', 0}, {0x1f7c27c6193a794d, u'H', 0}, {0x29dc2bd684f6ecf3, u'U', 0},
    {0x4afc538989ab4981, u'I', 0}, {0x4d382f8955d9e618, u'-', 0}, {0x50facf832499ce44, u'P', 0},
    {0x565ae1831ef6146e, u'F', 0}, {0x59b44e4a20eb69a4, u'R', 0}, {0x63a6334818ed72dc, u'M', 0},
    {0x7a66b777acc434b0, u'K', 0}, {0x9c5892415a6f0f80, u'D', 0}, {0xa9992270f74fbeae, u'N', 0},
    {0xb90f067428b14b10, u'V', 0}, {0xdf0cdc0e440efa35, u'L', 0}, {0xe50bf6328b779d02, u'S', 0},
    {0xf114f7774c962115, u'Y', 0}, {0xf4eaa7ba9651e4c4, u'E', 0}, {0xfd966e8e41450ff4, u'W', 0},
}};
// clang-format on
} // namespace

std::span<const DiscLetter> disc_letters(DiscFont font) {
    switch (font) {
    case DiscFont::dialogue:
        return dialogue_letters;
    case DiscFont::sign:
        return sign_letters;
    case DiscFont::message:
        return message_letters;
    }
    return {};
}
} // namespace kf::text
