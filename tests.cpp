#include "Algorithm.h"
#include "Phi.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool containsPhi(const std::vector<Phi>& values, const Phi& wanted) {
    for (const Phi& value : values) {
        if (value == wanted) {
            return true;
        }
    }
    return false;
}

bool containsTransition(const RA& automaton, int from, const Phi& phi, int to) {
    for (const RATransition& transition : automaton.delta) {
        if (transition.from == from && transition.to == to && automaton.getPhi(transition.phi) == phi) {
            return true;
        }
    }
    return false;
}

std::vector<Phi> paperPhis() {
    return {
        Phi::fromClasses(2, {{0, 2}, {1}, {3, 4}}),
        Phi::fromClasses(2, {{0}, {1, 3}, {2, 4}}),
        Phi::fromClasses(2, {{0}, {1}, {2, 3, 4}}),
        Phi::fromClasses(2, {{0, 1, 4}, {2, 3}}),
        Phi::fromClasses(2, {{0, 2}, {1, 3}, {4}}),
        Phi::fromClasses(2, {{0, 2, 4}, {1, 3}}),
        Phi::fromClasses(2, {{0, 2}, {1, 3, 4}}),
        Phi::fromClasses(2, {{0, 2, 3}, {1, 4}}),
        Phi::fromClasses(2, {{0, 2, 3, 4}, {1}}),
        Phi::fromClasses(2, {{0, 2, 3}, {1}, {4}})
    };
}

void testPaperCompositions() {
    const std::vector<Phi> phi = paperPhis();
    const auto middle = Phi::composeMiddle(phi[0].inverse(), phi[0]);
    require(middle.size() == 3U, "middle composition must have three results");
    require(containsPhi(middle, phi[4]), "middle composition is missing phi4");
    require(containsPhi(middle, phi[5]), "middle composition is missing phi5");
    require(containsPhi(middle, phi[6]), "middle composition is missing phi6");

    for (int index = 4; index <= 6; ++index) {
        const auto withPhi2 = Phi::composeRight(phi[static_cast<std::size_t>(index)], phi[2]);
        require(withPhi2.size() == 1U && withPhi2[0] == phi[2],
                "right composition with phi2 is wrong");
        require(Phi::composeRight(phi[static_cast<std::size_t>(index)], phi[3]).empty(),
                "right composition with phi3 must be empty");
    }
    require(phi[0].inverse().inverse() == phi[0], "inverse must be an involution");

    const Phi thesisFirst = Phi::fromClasses(3, {{0, 3, 5}, {1, 4}, {2, 6}});
    const Phi thesisSecond = Phi::fromClasses(3, {{0, 2, 5}, {1, 4, 6}, {3}});
    const Phi thesisExpected1 = Phi::fromClasses(3, {{0, 5}, {1, 4}, {2, 3, 6}});
    const Phi thesisExpected2 = Phi::fromClasses(3, {{0, 5}, {1, 4}, {2, 6}, {3}});
    const auto thesisComposition = Phi::composePre(thesisFirst, thesisSecond);
    require(thesisComposition.size() == 2U,
            "the thesis Comp example must have two results");
    require(containsPhi(thesisComposition, thesisExpected1),
            "the thesis Comp example is missing its first result");
    require(containsPhi(thesisComposition, thesisExpected2),
            "the thesis Comp example is missing its second result");
}

void testPrePop() {
    //pop分岐が (p,phi0)->q を追加することを検証する。
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});
    RPDS rpds(1);
    rpds.addState(0);
    rpds.addState(1);
    rpds.addPhi(0, allEqual);
    Rule pop;
    pop.q1 = 0;
    pop.phi = 0;
    pop.q2 = 1;
    rpds.addRule(pop);

    RA input(1);
    input.addInitialState(0);
    input.addInitialState(1);
    input.addState(2);
    input.addFinalState(2);
    input.addPhi(0, allEqual);
    input.addTransition({1, 0, 2});

    const RA result = Algorithm().preStar(rpds, input);
    require(containsTransition(result, 0, allEqual, 1),
            "pre* pop saturation did not add the paper's pop transition");
}

void testPreReplaceAndPush() {
    // pre*のreplace/push分岐をk=1の最小構成で個別に通す。
    const Phi keep = Phi::fromClasses(1, {{0, 1}, {2}});
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});

    for (const bool pushCase : {false, true}) {
        RPDS rpds(1);
        rpds.addState(0);
        rpds.addState(1);
        rpds.addPhi(0, keep);
        Rule rule;
        rule.q1 = 0;
        rule.phi = 0;
        rule.q2 = 1;
        rule.gamma = pushCase ? std::vector<int>{0, 0} : std::vector<int>{0};
        rpds.addRule(rule);

        RA input(1);
        input.addInitialState(0);
        input.addInitialState(1);
        input.addState(2);
        input.addState(3);
        input.addFinalState(pushCase ? 3 : 2);
        input.addPhi(0, allEqual);
        input.addTransition({1, 0, 2});
        if (pushCase) {
            input.addTransition({2, 0, 3});
        }

        const RA result = Algorithm().preStar(rpds, input);
        require(containsTransition(result, 0, keep, pushCase ? 3 : 2),
                pushCase ? "pre* push branch did not add its transition"
                         : "pre* replace branch did not add its transition");
    }
}

void testPostReplaceAndPopAcceptance() {
    // post*のreplace遷移追加と、pop時の受理条件追加を検証する。
    const Phi keep = Phi::fromClasses(1, {{0, 1}, {2}});
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});

    RPDS replaceRpds(1);
    replaceRpds.addState(0);
    replaceRpds.addState(1);
    replaceRpds.addPhi(0, keep);
    Rule replace;
    replace.q1 = 0;
    replace.phi = 0;
    replace.q2 = 1;
    replace.gamma = {0};
    replaceRpds.addRule(replace);

    RA replaceInput(1);
    replaceInput.addInitialState(0);
    replaceInput.addInitialState(1);
    replaceInput.addState(2);
    replaceInput.addFinalState(2);
    replaceInput.addPhi(0, keep);
    replaceInput.addTransition({0, 0, 2});
    const RA replaceResult = Algorithm().postStar(replaceRpds, replaceInput);
    require(containsTransition(replaceResult, 1, allEqual, 2),
            "post* replace branch did not add its transition");

    RPDS popRpds(1);
    popRpds.addState(0);
    popRpds.addState(1);
    popRpds.addPhi(0, keep);
    Rule pop;
    pop.q1 = 0;
    pop.phi = 0;
    pop.q2 = 1;
    popRpds.addRule(pop);

    RA popInput(1);
    popInput.addInitialState(0);
    popInput.addInitialState(1);
    popInput.addState(2);
    popInput.addFinalState(2);
    popInput.addPhi(0, keep);
    popInput.addTransition({0, 0, 2});
    const RA popResult = Algorithm().postStar(popRpds, popInput);
    require(popResult.hasAcceptCondition(1, keep.latter()),
            "post* pop branch did not add its accepting condition");
}

void testPostPaperExample() {
    const std::vector<Phi> phi = paperPhis();
    RPDS rpds(2);
    for (int state = 0; state <= 2; ++state) {
        rpds.addState(state);
    }
    rpds.addPhi(0, phi[0]);
    rpds.addPhi(1, phi[1]);
    Rule pop;
    pop.q1 = 0;
    pop.phi = 0;
    pop.q2 = 1;
    rpds.addRule(pop);
    Rule push;
    push.q1 = 1;
    push.phi = 1;
    push.q2 = 2;
    push.gamma = {0, 1};
    rpds.addRule(push);

    RA input(2);
    for (int state = 0; state <= 4; ++state) {
        input.addState(state);
    }
    for (int state = 0; state <= 2; ++state) {
        input.addInitialState(state);
    }
    input.addPhi(0, phi[0]);
    input.addPhi(2, phi[2]);
    input.addPhi(3, phi[3]);
    input.addTransition({0, 0, 3});
    input.addTransition({3, 2, 3});
    input.addTransition({3, 3, 4});
    input.addAcceptCondition(4, RegisterRelation::fromClasses(2, {{0, 1}}));

    const RA result = Algorithm().postStar(rpds, input);
    require(containsTransition(result, 1, phi[2], 3),
            "post* example is missing r5 = (p1, phi2) -> q1");

    int middleState = -1;
    for (const RATransition& transition : result.delta) {
        if (transition.from == 2 && result.getPhi(transition.phi) == phi[5]) {
            middleState = transition.to;
            break;
        }
    }
    require(middleState >= 0, "post* example is missing the push scaffold transition");
    require(containsTransition(result, middleState, phi[7], 3),
            "post* example is missing r6 = (<r1>, phi7) -> q1");
}

} // namespace

int main() {
    try {
        testPaperCompositions();
        testPrePop();
        testPreReplaceAndPush();
        testPostReplaceAndPopAcceptance();
        testPostPaperExample();
        std::cout << "All RPDS reproduction tests passed.\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "test failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
