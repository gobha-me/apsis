extends Node


func _ready() -> void:
	var pilot := ApsisPilot.new()
	if not check_flights(pilot) or not expect(pilot.start_pilot(), true, "restart for pilot year"):
		get_tree().quit(1)
		return
	print("godot digest ", pilot.run_pilot_year())
	get_tree().quit()


func check_flights(pilot: ApsisPilot) -> bool:
	if not expect(pilot.plan_to(4, false).get("status"), "no_state", "preview before start") \
			or not expect(pilot.queue_flight(4, false), "no_state", "queue before start") \
			or not expect(pilot.advance_day(), "no_state", "tick before start") \
			or not expect(pilot.start_pilot(), true, "start flight fixture"):
		return false
	var state := pilot.snapshot()
	if not expect(state.station, 0, "start station") or not expect(state.ready, true, "start ready"):
		return false
	trace_snapshot("start", state, pilot.state_digest())
	# The last ID would alias station 4 if narrowed to 32 bits before validation.
	for invalid in [-1, state.station_count, 4294967300]:
		if not expect(pilot.plan_to(invalid, false).get("status"), "invalid_destination", "preview invalid ID") \
				or not expect(pilot.queue_flight(invalid, false), "invalid_destination", "queue invalid ID"):
			return false
	if not expect(pilot.plan_to(0, false).get("status"), "same_station", "preview same station") \
			or not expect(pilot.queue_flight(0, false), "same_station", "queue same station"):
		return false
	for destination in [4, 0]:
		if not fly_to(pilot, destination, false):
			return false
	if not expect(pilot.plan_to(2, false).get("status"), "no_route", "preview unreachable station") \
			or not expect(pilot.queue_flight(2, false), "queued", "queue unreachable station") \
			or not expect(pilot.advance_day(), "rejected", "tick unreachable flight"):
		return false
	trace_snapshot("rejected", pilot.snapshot(), pilot.state_digest())
	return fly_to(pilot, 2, true)


func fly_to(pilot: ApsisPilot, destination: int, push: bool) -> bool:
	var origin: int = pilot.snapshot().station
	var plan := pilot.plan_to(destination, push)
	if not expect(plan.get("status"), "ok", "preview flight to %d" % destination):
		return false
	print("parity plan %d %d %d %d" % [destination, plan.legs, plan.days, plan.risk_per_mille])
	if not expect(pilot.queue_flight(destination, push), "queued", "queue flight") \
			or not expect(pilot.queue_flight(destination, push), "already_queued", "queue twice") \
			or not expect(pilot.run_pilot_year(), "", "pilot year with pending flight") \
			or not expect(pilot.advance_day(), "accepted", "tick flight departure"):
		return false
	var state := pilot.snapshot()
	trace_snapshot("first_tick", state, pilot.state_digest())
	if not expect(pilot.plan_to(origin, push).get("status"), "not_ready", "preview before ready") \
			or not expect(pilot.queue_flight(origin, push), "not_ready", "queue before ready"):
		return false
	for _day in range(1, 360):
		if not expect(pilot.advance_day(), "idle", "tick with no queued flight"):
			return false
		state = pilot.snapshot()
		if state.ready:
			trace_snapshot("arrival", state, pilot.state_digest())
			return expect(state.station, destination, "arrival station")
	push_error("Pilot failed to arrive ready at station %d within 360 days" % destination)
	return false


func trace_snapshot(phase: String, state: Dictionary, digest: String) -> void:
	print("parity %s %d %d %d %d %d %d %d %d %d %d %d %s" % [
		phase, state.day, state.station, state.system, state.station_count, int(state.ready),
		int(state.trip_active), state.trip_destination, state.leg_due, state.legs_flown,
		state.wallet, state.fuel, digest,
	])


func expect(actual: Variant, expected: Variant, context: String) -> bool:
	if actual == expected:
		return true
	push_error("%s: expected %s, got %s" % [context, str(expected), str(actual)])
	return false
