/*
 * test_ParamTree.cpp - unit tests for the library-neutral ParamTree
 */

#include <boost/test/unit_test.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "ParamTree.h"
#include "ParamTreeJson.h"

using OdinData::ParamTree;
using OdinData::ParamTreeException;
using OdinData::params_from_json;
using OdinData::params_to_json;
using Kind = ParamTree::Kind;

BOOST_AUTO_TEST_SUITE(ParamTreeBasics)

BOOST_AUTO_TEST_CASE(DefaultIsEmptyObject)
{
    ParamTree tree;
    BOOST_CHECK(tree.kind() == Kind::Object);
    BOOST_CHECK_EQUAL(tree.size(), 0u);
    BOOST_CHECK(!tree.has("anything"));
    BOOST_CHECK_EQUAL(params_to_json(tree), "{}");
}

BOOST_AUTO_TEST_CASE(SetAndGetScalars)
{
    ParamTree tree;
    tree.set("i", 42);
    tree.set("u64", std::uint64_t(1) << 63);
    tree.set("d", 2.5);
    tree.set("b", true);
    tree.set("s", "text");
    tree.set("u16", std::uint16_t(8080));

    BOOST_CHECK_EQUAL(tree.get<int>("i"), 42);
    BOOST_CHECK_EQUAL(tree.get<std::uint64_t>("u64"), std::uint64_t(1) << 63);
    BOOST_CHECK_EQUAL(tree.get<double>("d"), 2.5);
    BOOST_CHECK_EQUAL(tree.get<bool>("b"), true);
    BOOST_CHECK_EQUAL(tree.get<std::string>("s"), "text");
    BOOST_CHECK_EQUAL(tree.get<std::uint16_t>("u16"), 8080);

    BOOST_CHECK(tree.kind("i") == Kind::Int);
    BOOST_CHECK(tree.kind("u64") == Kind::UInt);
    BOOST_CHECK(tree.kind("d") == Kind::Double);
    BOOST_CHECK(tree.kind("s") == Kind::String);
}

BOOST_AUTO_TEST_CASE(NestedPathsCreateIntermediateObjects)
{
    ParamTree tree;
    tree.set("a/b/c", 1);
    tree.set("a/b/d", 2);
    tree.set("/a/e", 3); // leading slash ignored
    BOOST_CHECK(tree.kind("a") == Kind::Object);
    BOOST_CHECK_EQUAL(tree.get<int>("a/b/c"), 1);
    BOOST_CHECK_EQUAL(tree.get<int>("/a/b/d"), 2);
    BOOST_CHECK_EQUAL(tree.get<int>("a/e"), 3);
    BOOST_CHECK((tree.names("a/b") == std::vector<std::string> { "c", "d" }));
}

BOOST_AUTO_TEST_CASE(ArraysAppendIndexAndVectors)
{
    ParamTree tree;
    tree.set("dims[]", 2048);
    tree.set("dims[]", 1024);
    BOOST_CHECK(tree.kind("dims") == Kind::Array);
    BOOST_CHECK_EQUAL(tree.size("dims"), 2u);
    BOOST_CHECK_EQUAL(tree.get<int>("dims/1"), 1024);
    BOOST_CHECK((tree.get<std::vector<int>>("dims") == std::vector<int> { 2048, 1024 }));

    tree.set("ips", std::vector<std::string> { "10.0.0.1", "10.0.0.2" });
    BOOST_CHECK_EQUAL(tree.get<std::string>("ips/0"), "10.0.0.1");
    BOOST_CHECK((tree.get<std::vector<std::uint16_t>>("dims") == std::vector<std::uint16_t> { 2048, 1024 }));
}

BOOST_AUTO_TEST_CASE(DefaultsOnlyApplyWhenMissing)
{
    ParamTree tree;
    tree.set("present", 5);
    tree.set("text", "abc");
    BOOST_CHECK_EQUAL(tree.get<int>("present", 9), 5);
    BOOST_CHECK_EQUAL(tree.get<int>("missing", 9), 9);
    BOOST_CHECK_THROW(tree.get<int>("text", 9), ParamTreeException); // present but wrong type
}

BOOST_AUTO_TEST_CASE(CheckedConversions)
{
    ParamTree tree;
    tree.set("big", std::int64_t(1) << 40);
    tree.set("neg", -1);
    tree.set("whole", 3.0);
    tree.set("frac", 3.5);
    tree.set("list", std::vector<int> { 1, -2, 3 });

    BOOST_CHECK_THROW(tree.get<int>("big"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<unsigned int>("neg"), ParamTreeException);
    BOOST_CHECK_EQUAL(tree.get<int>("whole"), 3);
    BOOST_CHECK_THROW(tree.get<int>("frac"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<std::vector<unsigned int>>("list"), ParamTreeException); // element check
    BOOST_CHECK_THROW(tree.get<std::string>("neg"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<bool>("neg"), ParamTreeException);
    BOOST_CHECK_THROW(tree.get<int>("missing"), ParamTreeException);
}

BOOST_AUTO_TEST_CASE(SubtreesAreCopies)
{
    ParamTree tree;
    tree.set("plugin/hdf/frames", 10);
    tree.set("plugin/hdf/path", "/data");

    ParamTree hdf = tree.subtree("plugin/hdf");
    BOOST_CHECK_EQUAL(hdf.get<int>("frames"), 10);
    hdf.set("frames", 20);
    BOOST_CHECK_EQUAL(tree.get<int>("plugin/hdf/frames"), 10); // original unchanged

    tree.set("copy", hdf); // set a subtree
    BOOST_CHECK_EQUAL(tree.get<int>("copy/frames"), 20);
    BOOST_CHECK_EQUAL(tree.get<ParamTree>("copy"), hdf);
}

BOOST_AUTO_TEST_CASE(ElementsOfArrayOfObjects)
{
    ParamTree tree = params_from_json(R"([{"a":1},{"a":2},{"a":3}])");
    BOOST_CHECK(tree.kind() == Kind::Array);
    int sum = 0;
    for (const ParamTree& element : tree.elements()) {
        sum += element.get<int>("a");
    }
    BOOST_CHECK_EQUAL(sum, 6);
    BOOST_CHECK_EQUAL(tree.get<int>("1/a"), 2);
}

BOOST_AUTO_TEST_CASE(FromScalarAndArray)
{
    ParamTree scalar = ParamTree::from(7);
    BOOST_CHECK(scalar.kind() == Kind::Int);
    BOOST_CHECK_EQUAL(scalar.get<int>(""), 7);
    ParamTree arr = ParamTree::from(std::vector<double> { 1.5, 2.5 });
    BOOST_CHECK_EQUAL(arr.size(), 2u);
    BOOST_CHECK_THROW(scalar.set("x", 1), ParamTreeException); // cannot add member to an int
}

BOOST_AUTO_TEST_CASE(MergeIsDeepAndPrefixed)
{
    ParamTree tree = params_from_json(R"({"a":{"x":1,"y":2},"b":5})");
    tree.merge(params_from_json(R"({"a":{"y":20,"z":30},"c":7})"));
    BOOST_CHECK_EQUAL(tree.get<int>("a/x"), 1);
    BOOST_CHECK_EQUAL(tree.get<int>("a/y"), 20);
    BOOST_CHECK_EQUAL(tree.get<int>("a/z"), 30);
    BOOST_CHECK_EQUAL(tree.get<int>("c"), 7);

    tree.merge(params_from_json(R"({"k":1})"), "under/here");
    BOOST_CHECK_EQUAL(tree.get<int>("under/here/k"), 1);
}

BOOST_AUTO_TEST_CASE(Erase)
{
    ParamTree tree = params_from_json(R"({"a":{"b":1,"c":2},"l":[1,2,3]})");
    BOOST_CHECK(tree.erase("a/b"));
    BOOST_CHECK(!tree.has("a/b"));
    BOOST_CHECK(tree.erase("l/0"));
    BOOST_CHECK((tree.get<std::vector<int>>("l") == std::vector<int> { 2, 3 }));
    BOOST_CHECK(!tree.erase("nope"));
}

BOOST_AUTO_TEST_CASE(EqualityIgnoresOrderAndIntDoubleDistinction)
{
    BOOST_CHECK(params_from_json(R"({"a":1,"b":2})") == params_from_json(R"({"b":2,"a":1.0})"));
    BOOST_CHECK(params_from_json(R"({"a":[1,2]})") != params_from_json(R"({"a":[2,1]})"));
}

BOOST_AUTO_TEST_CASE(MalformedPathsThrowWithoutSideEffects)
{
    ParamTree tree;
    tree.set("scalar", 1);
    BOOST_CHECK_THROW(tree.set("", 1), ParamTreeException);
    BOOST_CHECK_THROW(tree.set("a//b", 1), ParamTreeException);
    BOOST_CHECK_THROW(tree.set("a[]/b", 1), ParamTreeException);
    BOOST_CHECK_THROW(tree.set("scalar/child", 1), ParamTreeException);
    BOOST_CHECK_EQUAL(params_to_json(tree), R"({"scalar":1})");
}

BOOST_AUTO_TEST_CASE(CopyAndMoveSemantics)
{
    ParamTree a;
    a.set("x", 1);
    ParamTree b = a;
    b.set("x", 2);
    BOOST_CHECK_EQUAL(a.get<int>("x"), 1);

    ParamTree c = std::move(a);
    BOOST_CHECK_EQUAL(c.get<int>("x"), 1);
    // A moved-from tree is a usable empty object
    BOOST_CHECK(a.kind() == Kind::Object); // NOLINT(bugprone-use-after-move)
    a.set("y", 3);
    BOOST_CHECK_EQUAL(a.get<int>("y"), 3);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(ParamTreeJson)

BOOST_AUTO_TEST_CASE(RoundTripPreservesInsertionOrder)
{
    const std::string text = R"({"z":1,"a":{"m":[1,-2,"s",true,null]},"b":"x"})";
    BOOST_CHECK_EQUAL(params_to_json(params_from_json(text)), text);
}

BOOST_AUTO_TEST_CASE(ParseErrorReportsOffset)
{
    try {
        params_from_json(R"({"a":1,})");
        BOOST_FAIL("expected exception");
    } catch (const ParamTreeException& e) {
        BOOST_CHECK(std::string(e.what()).find("offset") != std::string::npos);
    }
}

BOOST_AUTO_TEST_SUITE_END()
