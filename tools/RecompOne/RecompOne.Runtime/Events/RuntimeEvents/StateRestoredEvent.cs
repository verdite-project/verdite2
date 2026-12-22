namespace RecompOne.Runtime.Events;

/// <summary>0134. A save state has just replaced the whole machine. Anything remembered
/// about the game from before this moment is about another timeline: drop it. Raised
/// after every part is in place and before the game runs.</summary>
public sealed class StateRestoredEvent : GameEvent;
